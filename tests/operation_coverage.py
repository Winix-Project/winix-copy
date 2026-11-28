#!/usr/bin/python3
"""Real native operations, isolated trash and remote HTTP fixtures."""
import argparse
import hashlib
import http.server
import json
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import tempfile
import threading
import time

parser=argparse.ArgumentParser()
parser.add_argument('library',type=Path)
parser.add_argument('driver',type=Path)
parser.add_argument('--report',type=Path)
parser.add_argument('--inner',action='store_true')
a=parser.parse_args()
if not a.report and os.environ.get("WINIXCOPY_QA_DIRECTORY"):a.report=Path(os.environ["WINIXCOPY_QA_DIRECTORY"])/"operations.json"
if not a.inner:
    # Modern desktops may mount /tmp on tmpfs, which has no user trash. Keep
    # both the private trash and its fixtures on the user's home filesystem.
    with tempfile.TemporaryDirectory(prefix='wc-ops-', dir=Path.home()) as temporary:
        env=os.environ.copy()
        for kind in ('CONFIG','DATA','STATE','CACHE','RUNTIME'):
            folder=Path(temporary)/kind.lower();folder.mkdir(mode=0o700)
            env['XDG_'+kind+('_DIR' if kind=='RUNTIME' else '_HOME')]=str(folder)
        env.update(QT_QPA_PLATFORM='offscreen',QT_LOGGING_RULES='*.debug=false')
        result=subprocess.run(['dbus-run-session','--',os.sys.executable,__file__,*os.sys.argv[1:],'--inner'],env=env)
    raise SystemExit(result.returncode)

cases=[]
def manifest(folder):
    result={}
    for path in folder.rglob('*'):
        relative=str(path.relative_to(folder))
        result[relative]=('link',os.readlink(path)) if path.is_symlink() else ('directory',) if path.is_dir() else ('file',hashlib.sha256(path.read_bytes()).hexdigest())
    return result

with tempfile.TemporaryDirectory(prefix='winixcopy-operation-fixtures-', dir=Path.home()) as temporary:
    root=Path(temporary);env=os.environ|{'LD_LIBRARY_PATH':str(a.library.resolve()),'WINIXCOPY_LOG_DIRECTORY':str(root/'logs')}
    def run(mode,source,destination,operation,expected=None,success=True):
        started=time.monotonic()
        process=subprocess.run([str(a.driver.resolve()),mode,str(source),str(destination)],env=env,capture_output=True,text=True,timeout=90)
        assert process.stdout,(mode,process.returncode,process.stderr[-3000:])
        result=json.loads(process.stdout.strip().splitlines()[-1]);assert bool(process.returncode==0)==success,(mode,result,process.stderr[-3000:])
        assert result['log'],result
        # Native completion and asynchronous SQL delivery are separate. A slow
        # local sync may produce the bounded pending warning before recovery
        # finishes; still require the exact complete database below.
        if result['logError']:
            assert any(text in result['logError'] for text in (
                'The local journal has not finished after five seconds',
                'Local log journal durability is still unconfirmed.')),result
        deadline=time.monotonic()+45
        while True:
            try:
                with sqlite3.connect(result['log'],timeout=.2) as pending:
                    if pending.execute('SELECT active FROM meta').fetchone()==(0,):break
            except sqlite3.Error:pass
            assert time.monotonic()<deadline,('SQL delivery did not finish',mode,result)
            time.sleep(.05)
        with sqlite3.connect(result['log']) as connection:
            connection.row_factory=sqlite3.Row
            rows=[dict(row) for row in connection.execute('SELECT * FROM items ORDER BY id')]
            meta=dict(connection.execute('SELECT * FROM meta').fetchone())
            results=[dict(row) for row in connection.execute('SELECT * FROM results ORDER BY seq')]
            assert meta['version']==8 and meta['result_count']==len(results),(mode,meta)
            assert [row['seq'] for row in results]==list(range(1,len(results)+1)),(mode,results)
            assert not any(row['state'] in ('Pending','Running','Waiting','Paused','Not processed') for row in results),(mode,results)
            assert not connection.execute('PRAGMA foreign_key_check').fetchall(),mode
            plan=json.loads(meta['plan_json'])
            assert plan['engine']=='KIO' and plan['sources'],(mode,plan)
            assert not plan['resumeImplemented'] and not plan['verificationImplemented'],(mode,plan)
            if mode=='copy':assert plan['optionsCaptured'],(mode,plan)
            assert not connection.execute("SELECT 1 FROM results WHERE kind='Directory' AND operation='Copy' AND state='Completed'").fetchall(),mode
            assert connection.execute('PRAGMA integrity_check').fetchone()[0]=='ok'
        assert meta['operation']==operation and meta['active']==0,(mode,meta)
        assert len({row['identity'] for row in rows})==len(rows)
        assert [row['id'] for row in rows]==list(range(1,len(rows)+1))
        if success:
            assert meta['complete']==1 and meta['inventory_complete']==1,(mode,meta,rows)
            assert all(row['state']=='Completed' for row in rows),(mode,rows)
            assert meta['count']==meta['completed']==len(rows),(mode,meta)
        else:
            assert any(row['state']=='Failed' and row['error'] for row in rows),(mode,rows)
        if expected is not None:assert len(rows)==expected,(mode,len(rows),expected,rows)
        if a.report:
            retained=a.report.resolve().parent/'native-logs';retained.mkdir(exist_ok=True)
            saved=retained/f'{len(cases)+1:02d}-{mode}.sqlite'
            with sqlite3.connect(result['log']) as source_db, sqlite3.connect(saved) as target_db:source_db.backup(target_db)
            result['log']=str(saved)
        cases.append({'mode':mode,'operation':operation,'rows':len(rows),'results':len(results),'seconds':time.monotonic()-started,'result':'passed','publisher_log_warning':result['logError'],'log':result['log']})
        return rows
    source=root/'source';source.mkdir();(source/'nested').mkdir()
    for i in range(32):(source/'nested'/f'{i:03d}_ملف_%_long-recording-name-from-a-family-trip.txt').write_text(str(i))
    (source/'.hidden').write_bytes(b'hidden');(source/'link').symlink_to('.hidden')
    original=manifest(source);total=len(original)+1
    copied=root/'copied';run('copy',source,copied,'Copy',total);assert manifest(copied)==original
    move_parent=root/'move-parent';move_parent.mkdir();run('move',copied,move_parent,'Move',total)
    moved=move_parent/copied.name;assert not copied.exists() and manifest(moved)==original
    if Path('/dev/shm').is_dir() and os.stat('/dev/shm').st_dev!=root.stat().st_dev:
        with tempfile.TemporaryDirectory(prefix='winixcopy-cross-filesystem-',dir='/dev/shm') as other:
            parent=Path(other);run('move',moved,parent,'Move',total);away=parent/moved.name
            assert not moved.exists() and manifest(away)==original
            run('move',away,move_parent,'Move',total);assert manifest(moved)==original
    folder_before=root/'folder-before';shutil.copytree(source,folder_before,symlinks=True)
    folder_after=root/'folder-after';run('rename-as',folder_before,folder_after,'Rename',total);assert not folder_before.exists() and manifest(folder_after)==original
    old=root/'old-name.txt';old.write_text('rename-content');new=root/'new-name.txt'
    rows=run('rename-as',old,new,'Rename',1);assert not old.exists() and new.read_text()=='rename-content' and rows[0]['destination']==new.as_uri()
    batch=root/'batch';batch.mkdir()
    for name in ('a.txt','b.txt','c.txt'):(batch/name).write_text(name)
    before=len(list((root/'logs').glob('*.sqlite')));rows=run('batch-rename',batch,'-','Rename',3)
    assert len(list((root/'logs').glob('*.sqlite')))==before+1,'batch children created duplicate operation databases'
    assert sorted(p.name for p in batch.iterdir())==['renamed-001.txt','renamed-002.txt','renamed-003.txt']
    assert all(Path(row['destination'].removeprefix('file://')).exists() for row in rows)
    linked=root/'created-link';run('link',new,linked,'Link',1);assert linked.is_symlink() and linked.read_text()=='rename-content'
    trashed=root/'trash-fixture';shutil.copytree(source,trashed,symlinks=True)
    rows=run('trash',trashed,'-','Trash',total);assert not trashed.exists()
    trash_url=next(row['destination'] for row in rows if row['source']==trashed.as_uri());assert trash_url.startswith('trash:'),trash_url
    rows=run('restore',trash_url,'-','Restore',total)
    assert manifest(trashed)==original
    root_row=next(row for row in rows if row['source']==trash_url);assert root_row['destination']==trashed.as_uri(),root_row
    protected=root/'protected.txt';protected.write_text('keep')
    (trashed/'outside-link').symlink_to(protected)
    rows=run('delete',trashed,'-','Delete',total+1);assert not trashed.exists() and protected.read_text()=='keep'
    assert all(not row['destination'] for row in rows),'deletion invented destinations'
    run('delete',root/'missing-file','-','Delete',1,False)
    # Direct HTTP copy exercises actual KIO download and upload workers.
    payload=b'HTTP native fixture\n'*4000;uploaded={}
    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self,*args):pass
        def do_HEAD(self):
            if self.path=='/download.bin':self.send_response(200);self.send_header('Content-Length',str(len(payload)));self.end_headers()
            else:self.send_error(404)
        def do_GET(self):
            if self.path!='/download.bin':self.send_error(404);return
            self.send_response(200);self.send_header('Content-Length',str(len(payload)));self.end_headers();self.wfile.write(payload)
        def do_PUT(self):
            if self.headers.get('Transfer-Encoding','').lower()=='chunked':
                result=b''
                while True:
                    length=int(self.rfile.readline().strip(),16)
                    if not length:self.rfile.readline();break
                    result+=self.rfile.read(length);self.rfile.read(2)
            else:result=self.rfile.read(int(self.headers.get('Content-Length',0)))
            uploaded[self.path]=result;self.send_response(201);self.end_headers()
    server=http.server.ThreadingHTTPServer(('127.0.0.1',0),Handler);server.daemon_threads=True
    thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
    try:
        address=f'http://127.0.0.1:{server.server_port}';download=root/'download.bin'
        run('copy',address+'/download.bin',download,'Copy',1);assert download.read_bytes()==payload
        run('copy',download,address+'/uploaded.bin','Copy',1);assert uploaded['/uploaded.bin']==payload
    finally:server.shutdown();server.server_close()
report={'passed':len(cases),'cases':cases,'fixtures':'isolated temporary files and XDG trash; user files untouched'}
text=json.dumps(report,ensure_ascii=False,indent=2);print(text)
if a.report:a.report.write_text(text+'\n')
