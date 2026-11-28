#!/usr/bin/python3
"""Exact log/card association for native operations and real Ark job lifecycles."""
import dbus
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import time
import zipfile

build=Path(sys.argv[1]).resolve();core=Path(sys.argv[2]).resolve();widgets=Path(sys.argv[3]).resolve();qa=Path(sys.argv[4]).resolve();qa.mkdir(parents=True,exist_ok=True)
if '--inner' not in sys.argv:
    # Keep fixtures and their XDG trash on the home filesystem. A tmpfs /tmp
    # may not provide a user trash directory. Short runtime paths also keep
    # native KIO Unix sockets within their pathname limit.
    with tempfile.TemporaryDirectory(prefix='wc-bind-',dir=Path.home()) as temporary:
        env=os.environ.copy()
        for kind in ('CONFIG','DATA','STATE','CACHE','RUNTIME'):
            folder=Path(temporary)/kind.lower();folder.mkdir(mode=0o700);env['XDG_'+kind+('_DIR' if kind=='RUNTIME' else '_HOME')]=str(folder)
        env.update(QT_QPA_PLATFORM='offscreen',QT_QUICK_BACKEND='software',QT_LOGGING_RULES='*.debug=false',XDG_DATA_DIRS='/usr/local/share:/usr/share',XDG_CONFIG_DIRS='/etc/xdg')
        with (qa/'operation-binding-session.log').open('w') as output:
            result=subprocess.run(['dbus-run-session','--',sys.executable,__file__,*sys.argv[1:],'--inner'],env=env,stdout=output,stderr=output,timeout=160)
        print((qa/'operation-binding-session.log').read_text()[-7000:])
    raise SystemExit(result.returncode)

session=dbus.SessionBus();processes=[];cases=[]
def api():return dbus.Interface(session.get_object('org.winix.Copy','/WinixCopy'),'org.winix.Copy1')
def status():return json.loads(api().Status())
def wait(function,seconds=15):
    deadline=time.monotonic()+seconds
    while time.monotonic()<deadline:
        try:
            value=function()
            if value:return value
        except (dbus.DBusException,KeyError,sqlite3.Error):pass
        time.sleep(.02)
    raise AssertionError('timed out waiting for operation binding')

with tempfile.TemporaryDirectory(prefix='wc-ops-',dir=Path.home()) as temporary:
    root=Path(temporary);env=os.environ|{'WINIXCOPY_LOG_DIRECTORY':str(root/'logs')};os.environ['WINIXCOPY_LOG_DIRECTORY']=str(root/'logs')
    config=Path(env['XDG_CONFIG_HOME'])/'winixcopyrc';config.write_text('[Integration]\nEnabled=true\n')
    captured=env|{'LD_LIBRARY_PATH':str(core)+':'+str(widgets)}
    services=Path(env['XDG_DATA_HOME'])/'dbus-1/services';services.mkdir(parents=True)
    (services/'org.freedesktop.portal.Desktop.service').write_text('[D-BUS Service]\nName=org.freedesktop.portal.Desktop\nExec=/bin/false\n')
    output=(qa/'operation-binding-processes.log').open('w')
    def spawn(args,capture=False,pipe=False,cwd=None):
        process=subprocess.Popen(list(map(str,args)),env=captured if capture else env,stdout=subprocess.PIPE if pipe else output,stderr=output,text=pipe,cwd=cwd);processes.append(process);return process
    def save_log(path,name):
        target=qa/(name+'.sqlite')
        if target.exists():target.unlink()
        with sqlite3.connect(path) as source,sqlite3.connect(target) as destination:source.backup(destination)
        return str(target)
    try:
        qml=root/'Harness.qml';qml.write_text('import QtQuick\nimport "'+(build/'plasma').as_uri()+'" as C\nQtObject {property QtObject forwarder: C.Forwarder {}; readonly property bool active: forwarder.active; readonly property int count: forwarder.count}')
        monitor_file=(qa/'operation-bindings.log').open('w')
        monitor=subprocess.Popen(['dbus-monitor','--session',"interface='org.winix.Copy1',member='BindLog'"],stdout=monitor_file,stderr=monitor_file);processes.append(monitor)
        spawn([build/'winix-copy','--background']);spawn([build/'winixcopy-bridge-host',qml]);wait(lambda:session.name_has_owner('org.winix.CopyPlasmaBridge') and api().Ping()==1)
        def native(mode,source,destination):
            process=spawn([build/'winixcopy-capture-driver',mode,source,destination,'--visible'],True,True)
            stdout,_=process.communicate(timeout=35);assert process.returncode==0,(mode,stdout)
            result=json.loads(stdout.strip().splitlines()[-1]);path=result['log'];assert path,result
            if result['logError']:
                assert any(text in result['logError'] for text in (
                    'The local journal has not finished after five seconds',
                    'Local log journal durability is still unconfirmed.')),result
            # SQL delivery is asynchronous. Verify the committed final record
            # instead of comparing an early inventory with its pending results.
            def committed():
                with sqlite3.connect(path,timeout=.2) as connection:
                    row=connection.execute('SELECT active,complete,count,completed FROM meta').fetchone()
                    return row is not None and row[:2]==(0,1) and row[2]>0 and row[2]==row[3]
            wait(committed,45)
            monitor_file.flush();wait(lambda:path in (qa/'operation-bindings.log').read_text())
            card=next((job for job in status()['jobs'] if job.get('logPath')==path),None)
            if card:
                wait(lambda:any(job.get('logPath')==path and job['presentation'].get('itemCountSource')=='log' for job in status()['jobs']))
            with sqlite3.connect(path) as connection:
                total,completed=connection.execute('SELECT count,completed FROM meta').fetchone();assert total==completed
                rows=connection.execute('SELECT source,destination FROM items').fetchall()
            cases.append({'mode':mode,'exactBinding':True,'cardObserved':card is not None,'items':total,'publisherLogWarning':result['logError'],'log':save_log(path,'binding-'+mode)})
            return rows
        source=root/'source';source.mkdir()
        for i in range(1500):(source/f'{i:04d}.txt').write_text(str(i))
        copied=root/'copied';native('copy',source,copied)
        native('rename-as',copied,root/'renamed')
        rows=native('trash',root/'renamed','-');trash_url=next(destination for source_url,destination in rows if source_url==(root/'renamed').as_uri())
        native('restore',trash_url,'-');native('delete',root/'renamed','-')
        native('batch-rename',source,'-')
        # Ark publishes operation-level events; no item-completion inference is made.
        archive_source=root/'archive-source';archive_source.mkdir();block=os.urandom(4096)
        for i in range(20000):(archive_source/f'{i:05d}.bin').write_bytes(block)
        archive=root/'native.zip';extracted=root/'extracted';extracted.mkdir()
        def ark(name,arguments):
            existing={job.get('logPath') for job in status()['jobs']}
            process=spawn(['ark',*arguments],cwd=root)
            seen={};deadline=time.monotonic()+65
            while process.poll() is None and time.monotonic()<deadline:
                for job in status()['jobs']:
                    path=job.get('logPath')
                    if path and path not in existing:seen[path]=job
                time.sleep(.025)
            assert process.wait(timeout=5)==0,name
            for job in status()['jobs']:
                if job.get('logPath') and job['logPath'] not in existing:seen[job['logPath']]=job
            assert seen,(name,'Ark did not publish an observable job')
            for i,(path,job) in enumerate(seen.items()):
                def complete():
                    with sqlite3.connect(path) as connection:return connection.execute('SELECT active FROM meta').fetchone()[0]==0
                wait(complete)
                with sqlite3.connect(path) as connection:
                    scope,total,completed=connection.execute('SELECT scope,count,completed FROM meta').fetchone();assert scope=='operation' and total==completed==1,(name,scope,total,completed)
                    assert connection.execute('SELECT state,kind FROM items').fetchone()==('Completed','Operation')
                assert job['presentation'].get('itemCountSource')=='native'
                cases.append({'mode':name,'scope':'operation','perFileEventsClaimed':False,'log':save_log(path,name+str(i))})
        ark('archive-compress',['--add-to',str(archive),archive_source.name])
        with zipfile.ZipFile(archive) as zipped:assert len([x for x in zipped.infolist() if not x.is_dir()])==20000
        ark('archive-extract',['--batch','--destination',str(extracted),str(archive)])
        files=[p for p in extracted.rglob('*') if p.is_file()];assert len(files)==20000 and all(p.read_bytes()==block for p in files)
        (qa/'operation-bindings.json').write_text(json.dumps({'passed':len(cases),'cases':cases,'archiveFiles':20000},indent=2)+'\n')
        print(json.dumps(cases,indent=2),flush=True)
    finally:
        for process in reversed(processes):
            if process.poll() is None:
                process.terminate()
                try:process.wait(timeout=3)
                except subprocess.TimeoutExpired:process.kill();process.wait()
        output.close()
