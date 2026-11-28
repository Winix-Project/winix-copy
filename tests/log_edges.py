#!/usr/bin/python3
"""Native error/cancel/conflict and runtime logging failure checks."""
import argparse
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile
import time

p=argparse.ArgumentParser();p.add_argument('library',type=Path);p.add_argument('driver',type=Path);p.add_argument('--report',type=Path);a=p.parse_args()
cases=[]
with tempfile.TemporaryDirectory(prefix='winixcopy-log-edges-') as temporary:
    root=Path(temporary);logs=root/'logs';env=os.environ|{'LD_LIBRARY_PATH':str(a.library.resolve()),'WINIXCOPY_LOG_DIRECTORY':str(logs),'QT_QPA_PLATFORM':'offscreen','QT_LOGGING_RULES':'*.debug=false'}
    for name in ['CONFIG','DATA','CACHE','STATE']:
        folder=root/name.lower();folder.mkdir();env['XDG_'+name+'_HOME']=str(folder)
    source=root/'source';source.mkdir()
    for i in range(5000):(source/f'{i:06d}.txt').write_text(str(i))
    def run(mode,src,dst,**extra):
        result=subprocess.run([str(a.driver.resolve()),mode,str(src),str(dst)],env=env|extra,capture_output=True,text=True,timeout=120)
        assert result.stdout,(result.returncode,result.stderr[-3000:])
        report=json.loads(result.stdout.strip().splitlines()[-1])
        return result,report
    def db(report):return sqlite3.connect(report['log'])
    result,report=run('cancel',source,root/'cancelled');assert result.returncode!=0 and report['completed']>=20,report
    with db(report) as con:
        assert con.execute('SELECT count FROM meta').fetchone()[0]==5001
        assert con.execute("SELECT COUNT(*) FROM items WHERE state IN ('Running','Pending')").fetchone()[0]==0
        assert con.execute("SELECT COUNT(*) FROM items WHERE state='Not processed'").fetchone()[0]>0
    cases.append('cancellation retains all 5000 files and terminal states')
    sample=source/'000000.txt';conflict=root/'conflict.txt';conflict.write_text('keep')
    result,report=run('skip',sample,conflict);assert result.returncode==0
    with db(report) as con:assert con.execute('SELECT state FROM items').fetchone()==('Skipped',)
    assert conflict.read_text()=='keep';cases.append('explicit native skip is recorded without modifying the destination')
    result,report=run('rename',sample,conflict);assert result.returncode==0
    with db(report) as con:
        row=con.execute('SELECT destination,state FROM items').fetchone();assert row[0]!=conflict.as_uri() and row[1]=='Completed',row
    cases.append('native rename records the actual final destination')
    result,report=run('overwrite',sample,conflict);assert result.returncode==0 and conflict.read_text()==sample.read_text()
    with db(report) as con:assert 'Replacing' in con.execute('SELECT detail FROM items').fetchone()[0]
    cases.append('overwrite preserves its explanation')
    directory=root/'directory-skip';(directory/'nested').mkdir(parents=True)
    (directory/'nested/a.txt').write_text('first');(directory/'nested/b.txt').write_text('second')
    parent=root/'directory-conflict';parent.mkdir();(parent/directory.name).write_text('keep')
    result,report=run('skip',directory,parent);assert result.returncode==0,report
    assert (parent/directory.name).read_text()=='keep'
    # The publisher confirms its local journal before returning; SQLite
    # delivery is asynchronous. Assert the final database, not an early page.
    deadline=time.monotonic()+15
    while True:
        with db(report) as con:
            if con.execute('SELECT active FROM meta').fetchone()==(0,):break
        assert time.monotonic()<deadline,('directory skip log did not finish',report)
        time.sleep(.02)
    with db(report) as con:
        assert con.execute('SELECT state FROM items ORDER BY id').fetchall()==[('Skipped',)]*4
        assert con.execute('SELECT complete,active,count FROM meta').fetchone()==(1,0,4)
        assert con.execute('PRAGMA integrity_check').fetchone()==('ok',)
    cases.append('native directory skip resolves the open root attempt and its entire subtree')
    unreadable=root/'unreadable';unreadable.write_text('private');unreadable.chmod(0)
    result,report=run('copy-no-ui',unreadable,root/'denied');assert result.returncode!=0,report
    with db(report) as con:
        row=con.execute('SELECT state,error,detail FROM items').fetchone();assert row[0]=='Failed' and row[1]!=0 and row[2],row
    unreadable.chmod(0o600);cases.append('read permission failure includes state, code and reason')
    result,report=run('copy',root/'missing-source',root/'missing-target');assert result.returncode!=0
    with db(report) as con:
        row=con.execute('SELECT state,error,detail FROM items').fetchone();assert row[0]=='Failed' and row[1]!=0 and row[2],row
        assert con.execute('SELECT complete,count FROM meta').fetchone()==(1,1)
    cases.append('missing source is a recorded file failure, not a fabricated logging failure')
    for strict in ['0','1']:
        destination=root/f'writer-failure-{strict}'
        marker=root/f'fault-{strict}';marker.write_text('')
        try:
            result,report=run('runtime-failure',source,destination,WINIXCOPY_LOG_STOP_ON_FAILURE=strict,
                WINIXCOPY_TEST_STORAGE_ROOT=str(logs),WINIXCOPY_TEST_STORAGE_FAULT=str(marker),
                WINIXCOPY_LOG_RECOVERY_DIRECTORY=str(root/f'recovery-fault-{strict}'),
                LD_PRELOAD=str(a.driver.resolve().parent/'libwinixcopy-test-storage-fault.so'))
        finally:
            marker.write_text('')
        copied=len(list(destination.glob('*.txt')))
        assert report['injected']=='storage-full',report
        assert report['logError'],(strict,report,result.stderr[-2000:])
        if strict=='0':assert result.returncode==0 and copied==5000,(report,copied)
        else:assert result.returncode!=0 and copied<5000,(report,copied)
        deadline=time.monotonic()+15
        while True:
            with db(report) as con:
                terminal=con.execute('SELECT active,complete,count FROM meta').fetchone()
                if terminal[0]==0:
                    assert terminal[1:]==(1,5001),terminal
                    assert con.execute('PRAGMA integrity_check').fetchone()==('ok',)
                    break
            assert time.monotonic()<deadline,('persistent storage fault did not recover',terminal)
            time.sleep(.05)
        cases.append({'runtimeLoggingFailureStopEnabled':strict=='1','copied':copied,'error':report['logError'],'recovered':True})
    destination=root/'interrupted'
    process=subprocess.Popen([str(a.driver.resolve()),'copy',str(source),str(destination)],env=env,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    deadline=time.monotonic()+20
    while time.monotonic()<deadline:
        if destination.exists() and len(list(destination.glob('*.txt')))>=20:break
        assert process.poll() is None,'transfer finished before interruption'
        time.sleep(.005)
    process.kill();process.wait(timeout=5)
    latest=sorted(logs.glob('*.sqlite'))[-1]
    deadline=time.monotonic()+5
    while True:
        with sqlite3.connect(latest) as con:
            final=con.execute('SELECT active,complete,count,error FROM meta').fetchone()
            assert con.execute('PRAGMA integrity_check').fetchone()==('ok',)
        if final[0]==0:break
        assert time.monotonic()<deadline,('isolated writer did not close after publisher exit',final)
        time.sleep(.02)
    assert final[:3]==(0,0,5001) and final[3]!=0,final
    cases.append('originating-process crash closes the isolated writer with readable, explicitly incomplete inventory')
report={'passed':len(cases),'cases':cases};text=json.dumps(report,ensure_ascii=False,indent=2);print(text)
if a.report:a.report.write_text(text+'\n')
