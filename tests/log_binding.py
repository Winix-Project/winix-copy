#!/usr/bin/python3
"""Exact native JobView binding, fresh operations and concurrent live logs."""
import dbus
import http.server
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time

project=Path(__file__).resolve().parent.parent
qa=Path(os.environ.get('WINIXCOPY_QA_DIRECTORY',project/'qa/operation-log-reset-20261119'));qa.mkdir(parents=True,exist_ok=True)
if '--inner' not in sys.argv:
    with tempfile.TemporaryDirectory(prefix='winixcopy-log-binding-') as temporary:
        env=os.environ.copy()
        for kind in ['CONFIG','DATA','CACHE','STATE','RUNTIME']:
            path=Path(temporary)/kind.lower();path.mkdir(mode=0o700)
            env['XDG_'+kind+('_DIR' if kind=='RUNTIME' else '_HOME')]=str(path)
        env.update(QT_QPA_PLATFORM='offscreen',QT_QUICK_BACKEND='software',XDG_DATA_DIRS='/usr/local/share:/usr/share',XDG_CONFIG_DIRS='/etc/xdg')
        with (qa/'binding-session.log').open('w') as log:
            result=subprocess.run(['dbus-run-session','--',sys.executable,__file__,*sys.argv[1:],'--inner'],env=env,stdout=log,stderr=log,timeout=100)
        output=(qa/'binding-session.log').read_text()
        print('\n'.join(line for line in output.splitlines() if line.startswith('PASS ')) if result.returncode==0 else output[-9000:])
    raise SystemExit(result.returncode)

build=Path(sys.argv[1]).resolve();core=Path(sys.argv[2]).resolve();widgets=Path(sys.argv[3]).resolve()
session=dbus.SessionBus();processes=[];passed=[]
def check(ok,name):
    assert ok,name
    passed.append(name);print('PASS '+name,flush=True)
def wait(fn,seconds=20):
    deadline=time.monotonic()+seconds
    while time.monotonic()<deadline:
        try:
            result=fn()
            if result:return result
        except (dbus.DBusException,KeyError):pass
        time.sleep(.05)
    print('LAST STATUS',status(),flush=True)
    raise AssertionError('Timed out: '+str(fn))
def api():return dbus.Interface(session.get_object('org.winix.Copy','/WinixCopy'),'org.winix.Copy1')
def status():return json.loads(api().Status())
with tempfile.TemporaryDirectory(prefix='winixcopy-bound-files-') as temporary:
    root=Path(temporary);env=os.environ.copy();env['QT_LOGGING_RULES']='*.debug=false';env['WINIXCOPY_LOG_DIRECTORY']=str(root/'logs');os.environ['WINIXCOPY_LOG_DIRECTORY']=str(root/'logs')
    config=Path(env['XDG_CONFIG_HOME'])/'winixcopyrc';config.write_text('[Integration]\nEnabled=true\n[Window]\nLogsVisible=true\nAutoClose=false\n')
    services=Path(env['XDG_DATA_HOME'])/'dbus-1/services';services.mkdir(parents=True)
    (services/'org.freedesktop.portal.Desktop.service').write_text('[D-BUS Service]\nName=org.freedesktop.portal.Desktop\nExec=/bin/false\n')
    capture=env|{'LD_LIBRARY_PATH':str(core)+':'+str(widgets)}
    log=(qa/'binding-processes.log').open('w')
    def spawn(args,captured=False):
        proc=subprocess.Popen(list(map(str,args)),env=capture if captured else env,stdout=log,stderr=log);processes.append(proc);return proc
    qml=root/'Harness.qml';qml.write_text('''import QtQuick
import "'''+(build/'plasma').as_uri()+'''" as C
QtObject {
  property QtObject forwarder: C.Forwarder {}
  readonly property bool active: forwarder.active
  readonly property int count: forwarder.count
  function resetJobDelegates() {
    forwarder.delegates.active = false;
    Qt.callLater(function() { forwarder.delegates.active = true; });
  }
}
''')
    body=b'x'*(2*1024*1024)
    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self,*args):pass
        def do_GET(self):
            self.send_response(200);self.send_header('Content-Length',str(len(body)));self.end_headers()
            try:
                for i in range(0,len(body),16384):self.wfile.write(body[i:i+16384]);self.wfile.flush();time.sleep(.025)
            except (BrokenPipeError,ConnectionResetError):pass
    server=http.server.ThreadingHTTPServer(('127.0.0.1',0),Handler);server.daemon_threads=True
    threading.Thread(target=server.serve_forever,daemon=True).start()
    def contents(path):
        with sqlite3.connect(path) as db:return db.execute('SELECT id,source,state,kind FROM items').fetchall()
    try:
        monitor_log=(qa/'binding-dbus.log').open('w')
        monitor=subprocess.Popen(['dbus-monitor','--session',"interface='org.winix.Copy1',member='BindLog'"],stdout=monitor_log,stderr=monitor_log);processes.append(monitor)
        spawn([build/'winix-copy','--background']);spawn([build/'winixcopy-bridge-host',qml])
        wait(lambda:session.name_has_owner('org.winix.CopyPlasmaBridge') and api().Ping()==1)
        source=root/'first-operation';source.mkdir()
        for i in range(12000):(source/f'{i:06d}_ع.txt').write_text(str(i))
        producer=spawn(['kioclient','--interactive','copy',source.as_uri(),(root/'first-target').as_uri()],True)
        first=wait(lambda:next((j for j in status()['jobs'] if j.get('logPath') and j['presentation'].get('itemCountSource')=='log'),None))
        first_path=first['logPath'];check(Path(first_path).parent==root/'logs','native JobView is bound to its exact source-side database')
        host=dbus.Interface(session.get_object('org.winix.CopyTestBridge','/Host'),'org.winix.CopyTestBridge1')
        check(host.ResetJobDelegates(),'native notification delegates can be reconstructed during a live copy')
        time.sleep(.2)
        restored=wait(lambda:next((j for j in status()['jobs'] if j.get('token')==first['token'] and j.get('logPath')==first_path and j['presentation'].get('itemCountSource')=='log'),None))
        check(bool(restored),'live native identity and exact log survive notification model reconstruction')
        current=wait(lambda:next((j for j in status()['jobs'] if j.get('logPath')==first_path and j.get('totalFiles')==12000 and j['presentation'].get('totalItems')==12001),None))
        check(current['presentation']['itemCountSource']=='log' and current['totalFiles']==12000,'progress uses the recorded inventory including the source directory')
        check(producer.wait(timeout=40)==0,'first real 12,000-file copy completes')
        # Native completion and the independent writer's final commit are asynchronous.
        # Keep the complete exact inventory assertion, waiting for its committed snapshot.
        def committed_inventory():
            rows=contents(first_path)
            return rows if len(rows)==12001 and sum(r[3]!='Directory' for r in rows)==12000 and len({r[1] for r in rows})==12001 and all(r[2]=='Completed' for r in rows) else None
        rows=wait(committed_inventory)
        check(bool(rows),'every file and directory recorded once with completed state')
        def completed_snapshot():
            snapshot=status()
            job=next((j for j in snapshot['jobs'] if j.get('logPath')==first_path),None)
            return snapshot if job and job['presentation'].get('completedItems')==12001 else None
        finished=wait(completed_snapshot)
        job=next(j for j in finished['jobs'] if j.get('logPath')==first_path)
        check(job['presentation']['itemProgressText']=='12001 of 12001 items completed' and finished['logs']['rows']==12001 and finished['logs']['completedItems']==12001,'hidden log and progress share the exact completed inventory snapshot')
        check(not status()['logs']['visible'] and not status()['maximized'] and status()['width']==450,'native operation starts at standard width with logs closed despite saved preferences')
        check(status()['logs']['cachedRows']<=512,'hidden log reader keeps its SQL cache bounded')
        check(bool(api().ConfigureWindow(json.dumps({'autoClose':True}))),'completed inventory stays available until checked, then normal automatic closing resumes')
        wait(lambda:not status()['jobs']);check(status()['logs']['rows']==0 and not status()['logs']['path'],'completion clears the displayed operation and old rows')
        def remote(name):return spawn(['kioclient','--interactive','copy',f'http://127.0.0.1:{server.server_port}/{name}',(root/name).as_uri()],True)
        one=remote('second-only.bin')
        second=wait(lambda:next((j for j in status()['jobs'] if j.get('logPath') and j['logPath']!=first_path),None))
        second_path=second['logPath'];wait(lambda:status()['logs']['path']==second_path and len(contents(second_path))==1)
        second_rows=contents(second_path);check(len(second_rows)==1 and second_rows[0][0]==1 and 'second-only.bin' in second_rows[0][1],'new operation starts at ID 1 and contains only its own file')
        two=remote('third-only.bin')
        third=wait(lambda:next((j for j in status()['jobs'] if j.get('logPath') not in (None,first_path,second_path)),None))
        third_path=third['logPath'];wait(lambda:status()['logs']['path']==third_path)
        snapshot=status();check(not snapshot['logs']['visible'] and not snapshot['maximized'] and snapshot['logs']['contentWidth']==448 and snapshot['width']==450+snapshot['logs']['scrollGutter'] and snapshot['height']<=snapshot['logs']['automaticHeightLimit'],'concurrent new operations preserve content width within the automatic height cap')
        time.sleep(.6);check(status()['logs']['path']==third_path,'updates from an older concurrent operation cannot replace the new log')
        check(one.wait(timeout=20)==0 and two.wait(timeout=20)==0,'concurrent native copies complete')
        check([r[0] for r in contents(third_path)]==[1] and 'third-only.bin' in contents(third_path)[0][1],'concurrent operations retain distinct IDs and records')
        owner=str(session.get_name_owner('org.kde.JobViewServer'))
        check(not api().BindLog(':999.999','/JobViewServer/JobView_1',first_path,'') and not api().BindLog(owner,'/unrelated/1',first_path,''),'binding rejects a stale server owner and invalid native identity')
        wait(lambda:not status()['jobs']);check(not status()['visible'] and status()['logs']['rows']==0,'final completion closes the window without leaving stale logs')
        (qa/'binding-results.json').write_text(json.dumps({'passed':passed,'files':12000,'missing':0,'duplicates':0},indent=2)+'\n')
    finally:
        server.shutdown()
        for proc in reversed(processes):
            if proc.poll() is None:
                proc.terminate()
                try:proc.wait(timeout=3)
                except subprocess.TimeoutExpired:proc.kill();proc.wait()
        log.close()
