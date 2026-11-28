#!/usr/bin/python3
"""Small real KIO copies survive SQL faults; all data is generated here.

The detailed errno, dependency, crash/reboot and 60s watchdog cases live in
log_recovery.py. This suite checks the native boundary without large copies.
"""
import argparse
import hashlib
import json
import os
import shutil
from pathlib import Path
import sqlite3
import subprocess
import tempfile
import time

p=argparse.ArgumentParser();p.add_argument('library',type=Path);p.add_argument('driver',type=Path);p.add_argument('--report',type=Path);a=p.parse_args()
helper=a.driver.resolve().parent/'winix-copy-log-writer'
cases=[]
with tempfile.TemporaryDirectory(prefix='winixcopy-native-log-recovery-') as temporary:
    root=Path(temporary);source=root/'source';source.mkdir()
    for i in range(64):(source/f'{i:05d}.txt').write_bytes((str(i)+' real KIO fixture\n').encode()*8)
    expected={f.name:hashlib.sha256(f.read_bytes()).hexdigest() for f in source.iterdir()}
    base=os.environ|{'LD_LIBRARY_PATH':str(a.library.resolve()),'QT_QPA_PLATFORM':'offscreen','QT_LOGGING_RULES':'*.debug=false','WINIXCOPY_LOG_WRITER':str(helper)}
    for mode,strict in [('copy',False),('writer-crash',False),('writer-truncate',False),('missing-helper',False),('missing-helper',True),('disabled',False),('move',False),('isolated-profile',False)]:
        name=f'{mode}-{int(strict)}';profile=root/name;profile.mkdir();logs=profile/'logs';target=profile/'target'
        env=base|{'WINIXCOPY_LOG_DIRECTORY':str(logs),'WINIXCOPY_LOG_RECOVERY_DIRECTORY':str(profile/'recovery'),'WINIXCOPY_LOG_STOP_ON_FAILURE':str(int(strict))}
        for kind in ('CONFIG','DATA','STATE','CACHE'):env['XDG_'+kind+'_HOME']=str(profile/kind.lower())
        if mode=='isolated-profile':
            env.pop('WINIXCOPY_LOG_RECOVERY_DIRECTORY')
            env['WINIXEXPLORER_DESKTOP_STATE_HOME']=str(profile/'shared-desktop-state')
        if mode=='missing-helper':env['WINIXCOPY_LOG_WRITER']=str(profile/'not-installed')
        if mode=='disabled':env['WINIXCOPY_LOG_ENABLED']='0'
        start=time.monotonic()
        origin=source
        if mode=='move':origin=profile/'move-source';shutil.copytree(source,origin)
        r=subprocess.run([str(a.driver.resolve()),mode,str(origin),str(target)],env=env,capture_output=True,text=True,timeout=20)
        assert r.stdout,(name,r.returncode,r.stderr[-2000:])
        report=json.loads(r.stdout.strip().splitlines()[-1])
        if strict:
            assert r.returncode==1 and report['error']==1,(name,report)
            assert len(list(target.glob('*.txt')))<64,(name,report)
        else:
            assert r.returncode==0,(name,report,r.stderr[-1000:])
            assert {f.name:hashlib.sha256(f.read_bytes()).hexdigest() for f in target.glob('*.txt')}==expected,name
        if mode in ('writer-crash','writer-truncate'):assert report['injected']=={'writer-crash':'SIGBUS','writer-truncate':'truncated-shm'}[mode],report
        if mode=='disabled':
            assert not report['log'] and not list(logs.glob('*.sqlite')),report
        else:
            if mode=='missing-helper':
                assert report['logError'],report
                service=subprocess.Popen([str(helper),'--recovery-service',env['WINIXCOPY_LOG_RECOVERY_DIRECTORY']],env=env|{'WINIXCOPY_LOG_WRITER':str(helper)},stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
            # The service's bounded restart backoff can reach thirty seconds.
            # Observe final exact SQL state beyond that window, rather than
            # classifying a retained retry as missing data after fifteen seconds.
            deadline=time.monotonic()+45
            while time.monotonic()<deadline:
                try:
                    with sqlite3.connect(report['log'],timeout=.2) as db:
                        meta=db.execute('SELECT active,complete,count,result_count,error FROM meta').fetchone()
                        pending=db.execute('SELECT COUNT(*) FROM delivery_receipts WHERE applied=0').fetchone()[0]
                        if meta[0]==0 and pending==0:break
                except sqlite3.Error:pass
                time.sleep(.05)
            else:raise AssertionError((name,'recovery did not finish',report))
            with sqlite3.connect(report['log']) as db:
                assert db.execute('PRAGMA integrity_check').fetchall()==[('ok',)],name
                assert db.execute('PRAGMA foreign_key_check').fetchall()==[],name
                if not strict:
                    recorded=1 if mode=='move' else 65
                    assert meta[:4]==(0,1,65,recorded),(name,meta)
                    assert db.execute('SELECT COUNT(*),MIN(seq),MAX(seq) FROM results').fetchone()==(recorded,1,recorded),name
                    assert db.execute('SELECT COUNT(*) FROM attempts').fetchone()==(recorded,),name
                    if mode=='move':assert db.execute('SELECT evidence_scope FROM results').fetchone()==('subtree',) and not origin.exists(),name
                else:assert meta[4]==1,(name,meta)
            if mode=='missing-helper':service.wait(timeout=3)
            if mode=='isolated-profile':
                assert (profile/'shared-desktop-state/winixcopy/log-recovery/service.pid').exists(),name
                assert not (profile/'state/winixcopy/log-recovery').exists(),name
        cases.append({'case':name,'files':len(list(target.glob('*.txt'))),'seconds':round(time.monotonic()-start,3),'passed':True})
        print('PASS '+name,flush=True)
report={'passed':len(cases),'cases':cases};text=json.dumps(report,indent=2);print(text,flush=True)
if a.report:a.report.write_text(text+'\n')
