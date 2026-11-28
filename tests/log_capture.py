#!/usr/bin/python3
"""Real KIO capture checks; all files and state are isolated temporary fixtures."""
import argparse
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile
import time

p=argparse.ArgumentParser()
p.add_argument('library',type=Path)
p.add_argument('--files',type=int,default=1000)
p.add_argument('--report',type=Path)
a=p.parse_args()
report={'files':a.files,'cases':[]}
with tempfile.TemporaryDirectory(prefix='winixcopy-capture-') as temporary:
    root=Path(temporary)
    env=os.environ.copy()
    env.update(QT_QPA_PLATFORM='offscreen',QT_LOGGING_RULES='*.debug=false',LD_LIBRARY_PATH=str(a.library.resolve()))
    for variable,folder in [('XDG_CONFIG_HOME','config'),('XDG_STATE_HOME','state'),('XDG_DATA_HOME','data'),('XDG_CACHE_HOME','cache')]:
        (root/folder).mkdir();env[variable]=str(root/folder)
    logs=root/'logs';env['WINIXCOPY_LOG_DIRECTORY']=str(logs)
    def run(action,src,dst,**extra):
        args=['kioclient','--noninteractive','--platform','offscreen',action,str(src),str(dst)]
        start=time.monotonic()
        result=subprocess.run(args,env=env|extra,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True,timeout=600)
        return result,time.monotonic()-start
    def database():
        files=sorted(logs.glob('*.sqlite'));assert files,'no log created'
        return files[-1],sqlite3.connect(files[-1])
    source=root/'source';source.mkdir()
    for i in range(a.files):
        folder=source/f'{i//1000:04d}';folder.mkdir(exist_ok=True)
        (folder/f'{i:08d}_ع_%_quote\'.txt').write_bytes((str(i)+'\n').encode())
    (source/'.hidden').write_text('hidden')
    (source/'link').symlink_to('.hidden')
    expected={str(f.relative_to(source)) for f in source.rglob('*') if not f.is_dir()}
    expected_items=1+sum(1 for _ in source.rglob('*'))
    # Matched native engine, same fixture, logging disabled versus full capture.
    baseline=root/'without-logs'
    result,baseline_time=run('copy',source,baseline,WINIXCOPY_LOG_ENABLED='0');assert result.returncode==0,result.stderr
    assert not list(logs.glob('*.sqlite')),'disabled capture created a log'
    captured=root/'with-logs'
    result,capture_time=run('copy',source,captured);assert result.returncode==0,result.stderr
    path,db=database()
    rows=db.execute("SELECT source,destination,state,kind FROM items WHERE kind!='Directory'").fetchall()
    assert len(rows)==len(expected),(len(rows),len(expected),result.stderr[-2000:])
    assert len({r[0] for r in rows})==len(expected),'duplicate source'
    assert all(r[2]=='Completed' for r in rows),{r[2] for r in rows}
    assert db.execute('SELECT complete,inventory_complete,active FROM meta').fetchone()==(1,1,0)
    assert db.execute('SELECT count,completed,version FROM meta').fetchone()==(expected_items,expected_items,8)
    assert db.execute('SELECT message FROM meta').fetchone()==('',),'success must not show an error string'
    assert db.execute('PRAGMA integrity_check').fetchone()==('ok',)
    results=db.execute('SELECT seq,item_id,state,operation FROM results ORDER BY seq').fetchall()
    assert [r[0] for r in results]==list(range(1,expected_items+1))
    assert all(r[2] not in ('Pending','Running','Paused') for r in results)
    assert db.execute("SELECT COUNT(*) FROM results WHERE operation='Folder' AND state='Ready'").fetchone()[0]==expected_items-len(expected)
    assert not db.execute('PRAGMA foreign_key_check').fetchall()
    actual={str(f.relative_to(captured)) for f in captured.rglob('*') if not f.is_dir()}
    assert actual==expected,(len(actual),len(expected))
    # Verify generated content as a test; this does not enable a product Verify feature.
    assert all((captured/name).read_bytes()==(source/name).read_bytes() for name in expected)
    report.update(actualFiles=len(expected),baselineSeconds=baseline_time,loggedSeconds=capture_time,overheadPercent=(capture_time/baseline_time-1)*100,databaseBytes=path.stat().st_size,missing=0,duplicates=0)
    db.close();report['cases'].append('complete real copy, hidden file, symlink, Unicode/percent/quote paths, matching contents')
    # Native directory rename never visits children; inventory + subtree event must cover them.
    moved=root/'moved'
    result,seconds=run('move',captured,moved);assert result.returncode==0,result.stderr
    path,db=database()
    assert db.execute("SELECT COUNT(*) FROM items WHERE kind!='Directory'").fetchone()[0]==len(expected)
    assert db.execute("SELECT COUNT(*) FROM items WHERE state!='Completed'").fetchone()[0]==0
    assert db.execute('SELECT complete,active FROM meta').fetchone()==(1,0)
    assert db.execute('SELECT count,completed FROM meta').fetchone()==(expected_items,expected_items)
    assert db.execute('SELECT seq,evidence_scope FROM results').fetchall()==[(1,'subtree')]
    assert not captured.exists() and moved.exists()
    report['atomicMoveSeconds']=seconds;db.close();report['cases'].append('atomic directory move records every child')
    # A native failure must retain rows for all pre-inventoried files.
    failed_target=root/'failure';failed_target.mkdir();(failed_target/source.name).write_text('destination conflict')
    result,_=run('copy',source,failed_target);assert result.returncode!=0
    _,db=database()
    assert db.execute("SELECT COUNT(*) FROM items WHERE kind!='Directory'").fetchone()[0]==len(expected)
    assert db.execute('SELECT active,error FROM meta').fetchone()[0]==0
    db.close();report['cases'].append('native conflict/failure retains inventory and terminal states')
    # Unwritable logging destination: permissive continues, strict prevents first write.
    env['WINIXCOPY_LOG_DIRECTORY']='/proc/winixcopy-unwritable-fixture'
    sample=source/'.hidden'
    result,_=run('copy',sample,root/'permissive',WINIXCOPY_LOG_STOP_ON_FAILURE='0');assert result.returncode==0 and (root/'permissive').exists(),result.stderr
    result,_=run('copy',sample,root/'strict',WINIXCOPY_LOG_STOP_ON_FAILURE='1');assert result.returncode!=0 and not (root/'strict').exists(),result.stderr
    report['cases'].append('logging failure continues or stops according to policy')
text=json.dumps(report,ensure_ascii=False,indent=2)
print(text,flush=True)
if a.report:a.report.write_text(text+'\n')
