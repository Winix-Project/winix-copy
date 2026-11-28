#!/usr/bin/python3
"""Lifecycle races, exact result sets and cleanup; only generated log events."""
import argparse
import contextlib
import json
import os
from pathlib import Path
import select
import shutil
import signal
import sqlite3
import subprocess
import tempfile
import time

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('build',type=Path)
parser.add_argument('--case')
parser.add_argument('--report',type=Path)
args=parser.parse_args()
build=args.build.resolve()
results=[]


def wait(test,seconds=12):
    end=time.monotonic()+seconds
    while time.monotonic()<end:
        with contextlib.suppress(OSError,sqlite3.Error,json.JSONDecodeError):
            value=test()
            if value:return value
        time.sleep(.02)
    raise AssertionError('Lifecycle condition timed out')


class Fixture:
    def __init__(self,root,kind='',paused=False):
        self.root=root
        runtime=root/'runtime'
        runtime.mkdir(mode=0o700,exist_ok=True)
        self.gate=root/'gate'
        self.env=os.environ.copy()
        for key in ('WINIXEXPLORER_DESKTOP_CONFIG_HOME','WINIXEXPLORER_DESKTOP_STATE_HOME','WINIXCOPY_LOG_STOP_ON_FAILURE'):
            self.env.pop(key,None)
        self.env.update(WINIXCOPY_LOG_DIRECTORY=str(root/'logs'),WINIXCOPY_LOG_RECOVERY_DIRECTORY=str(root/'recovery'),
            WINIXCOPY_LOG_WRITER=str(build/'winix-copy-log-writer'),WINIXCOPY_LOG_ENABLED='1',
            XDG_CONFIG_HOME=str(root/'config'),XDG_STATE_HOME=str(root/'state'),XDG_RUNTIME_DIR=str(runtime),
            LD_PRELOAD=str(build/'libwinixcopy-test-recovery-gate.so'),WINIXCOPY_TEST_GATE_KIND=kind,
            WINIXCOPY_TEST_GATE_RECOVERY=str(root/'recovery'),WINIXCOPY_TEST_GATE=str(self.gate))
        if kind in ('publisher-lock','publisher-seal'):self.arm()
        self.process=subprocess.Popen([str(build/'winixcopy-log-recovery-driver')],env=self.env,
            stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True,bufsize=1)
        self.box=None
        if not paused:self.started()

    def arm(self):Path(str(self.gate)+'.armed').touch()
    def entered(self):wait(lambda:Path(str(self.gate)+'.ready').exists())
    def release(self):Path(str(self.gate)+'.release').touch()
    def reply(self):
        assert select.select([self.process.stdout],[],[],12)[0],'Publisher reply timeout'
        line=self.process.stdout.readline()
        assert line,('Publisher exited',self.process.poll())
        return json.loads(line)
    def started(self):
        state=self.reply()
        assert state['ok'],state
        self.box=Path(state['box']);self.database=Path(state['path'])
        return state
    def send(self,command,**values):
        self.process.stdin.write(json.dumps({'command':command}|values)+'\n');self.process.stdin.flush()
    def command(self,command,**values):self.send(command,**values);return self.reply()
    def sql(self,query):
        with sqlite3.connect(self.database.as_uri()+'?mode=ro',uri=True,timeout=.2) as db:return db.execute(query).fetchall()
    def finish(self,count):
        state=self.command('finish')
        assert self.process.wait(timeout=4)==0
        self.audit(count)
        assert not state.get('error'),state
    def audit(self,count):
        wait(lambda:not self.box.exists())
        assert self.sql('PRAGMA integrity_check')==[('ok',)]
        assert self.sql('PRAGMA foreign_key_check')==[]
        assert self.sql('SELECT active,complete FROM meta')==[(0,1)]
        assert self.sql('SELECT COUNT(*),MIN(seq),MAX(seq),COUNT(DISTINCT item_id) FROM results')==[(count,1,count,count)]
        assert self.sql('SELECT COUNT(*) FROM attempts')==[(count,)]
        assert self.sql('SELECT name FROM results ORDER BY seq')==[(f'file-{i}',) for i in range(count)]
        tickets,first,last,pending,outcomes=self.sql('SELECT COUNT(*),MIN(ticket),MAX(ticket),SUM(1-applied),SUM(result_event) FROM delivery_receipts')[0]
        assert first==1 and tickets==last and pending==0 and outcomes==count,(tickets,first,last,pending,outcomes)
        assert not Path(str(self.gate)+'.timeout').exists()
    def stop_helpers(self):
        # Only processes naming this exact generated recovery directory.
        recovery=str(self.root/'recovery').encode()
        for path in Path('/proc').iterdir():
            if not path.name.isdigit():continue
            with contextlib.suppress(OSError,ProcessLookupError):
                command=(path/'cmdline').read_bytes().split(b'\0')
                if command and command[0]==str(build/'winix-copy-log-writer').encode() and any(recovery in arg for arg in command[1:]):
                    os.kill(int(path.name),signal.SIGKILL)
    def close(self):
        self.release()
        if self.process.poll() is None:self.process.kill();self.process.wait(timeout=3)
        self.stop_helpers()


def startup(root):
    f=Fixture(root,'publisher-lock',paused=True)
    try:
        f.entered()
        boxes=list((root/'recovery').iterdir())
        assert len(boxes)==1,boxes
        box=boxes[0]
        worker=subprocess.run([str(build/'winix-copy-log-writer'),'--recover',str(box)],env=f.env,capture_output=True,timeout=5)
        assert worker.returncode==2 and box.exists() and not (box/'manifest.json').exists(), 'An unprotected manifest became visible to recovery'
        f.release();f.started()
        f.command('events',first=0,count=37);f.finish(37)
    finally:f.close()


def seal(root):
    f=Fixture(root,'publisher-seal')
    try:
        f.command('events',first=0,count=41);f.send('finish');f.entered()
        wait(lambda:f.sql('SELECT complete FROM meta')==[(1,)])
        time.sleep(.3)  # Several worker scans while the publisher still owns its lease.
        assert (f.box/'manifest.json').exists() and list(f.box.glob('*.batch')), 'Cleanup ran before the publisher finished syncing its seal'
        f.release();f.reply();assert f.process.wait(timeout=4)==0;f.audit(41)
    finally:f.close()


def final_batch(root):
    f=Fixture(root,'worker-scan')
    try:
        f.command('events',first=0,count=5);assert f.command('flush')['ok']
        f.arm();f.entered()
        f.command('events',first=5,count=17);f.send('finish')
        wait(lambda:(f.box/'closed.json').exists())
        f.release();state=f.reply();assert not state.get('error'),state
        assert f.process.wait(timeout=4)==0;f.audit(22)
    finally:f.close()


def missing_directory(root):
    f=Fixture(root)
    try:
        f.stop_helpers();shutil.rmtree(f.box)
        f.command('events',first=0,count=1)
        state=f.command('finish');assert f.process.wait(timeout=4)==0
        assert 'manifest is missing or unsafe' in state.get('error',''),state
        assert not f.box.exists(),'A journal write recreated a directory without its manifest'
    finally:f.close()


def removed_journal_stops_helpers(root):
    f=Fixture(root)
    def helpers():
        recovery=str(root/'recovery').encode()
        found=[]
        for path in Path('/proc').iterdir():
            if not path.name.isdigit():continue
            with contextlib.suppress(OSError):
                command=(path/'cmdline').read_bytes().split(b'\0')
                if command and command[0]==str(build/'winix-copy-log-writer').encode() and any(recovery in arg for arg in command[1:]):found.append(path.name)
        return found
    try:
        f.command('events',first=0,count=1);assert f.command('flush')['ok']
        assert helpers(),'The fixture needs live recovery workers'
        shutil.rmtree(root/'recovery')
        wait(lambda:not helpers(),seconds=4)
        assert not (root/'recovery').exists(),'Workers resurrected a removed journal root'
    finally:f.close()


def parallel(root):
    fixtures=[]
    try:
        # Shared recovery root, so service scans overlap other publishers' setup.
        for _ in range(12):fixtures.append(Fixture(root))
        for f in fixtures:f.command('events',first=0,count=29);f.send('finish')
        for f in fixtures:
            state=f.reply();assert not state.get('error'),state
            assert f.process.wait(timeout=4)==0;f.audit(29)
        assert not list((root/'recovery').glob('*/manifest.json'))
    finally:
        for f in fixtures:f.close()


for name,action in [('lock-before-manifest',startup),('seal-before-cleanup',seal),('final-batch-after-worker-scan',final_batch),
                    ('missing-journal-not-recreated',missing_directory),('removed-journal-stops-helpers',removed_journal_stops_helpers),('12-concurrent-publishers',parallel)]:
    if args.case and args.case!=name:continue
    start=time.monotonic()
    with tempfile.TemporaryDirectory(prefix='winixcopy-lifecycle-'+name+'-') as temporary:action(Path(temporary))
    results.append({'case':name,'passed':True,'seconds':round(time.monotonic()-start,3)})
    print('PASS '+name,flush=True)
report={'passed':len(results),'cases':results}
print(json.dumps(report,indent=2),flush=True)
if args.report:args.report.write_text(json.dumps(report,indent=2)+'\n')
