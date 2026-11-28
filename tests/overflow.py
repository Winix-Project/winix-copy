#!/usr/bin/python3
"""A rejected snapshot must restore native progress; no file operations."""
import dbus
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

build=Path(sys.argv[1]).resolve()
if '--inner' not in sys.argv:
    with tempfile.TemporaryDirectory(prefix='winixcopy-overflow-') as temporary:
        env=os.environ.copy()
        for key in list(env):
            if key.startswith('WINIXEXPLORER_DESKTOP_'):env.pop(key)
        for kind in ('CONFIG','DATA','CACHE','STATE','RUNTIME'):
            path=Path(temporary)/kind.lower();path.mkdir(mode=0o700)
            env['XDG_'+kind+('_DIR' if kind=='RUNTIME' else '_HOME')]=str(path)
        env.update(QT_QPA_PLATFORM='offscreen',QT_QUICK_BACKEND='software',QT_NO_XDG_DESKTOP_PORTAL='1')
        raise SystemExit(subprocess.run(['dbus-run-session','--',sys.executable,__file__,str(build),'--inner'],env=env).returncode)

bus=dbus.SessionBus()
if '--legacy' in sys.argv:
    import dbus.service
    from dbus.mainloop.glib import DBusGMainLoop
    from gi.repository import GLib
    DBusGMainLoop(set_as_default=True)
    # This branch needs a connection attached to the GLib main loop.
    bus=dbus.SessionBus(private=True)
    class Legacy(dbus.service.Object):
        @dbus.service.method('org.winix.Copy1',in_signature='',out_signature='i')
        def Ping(self):return 1
        @dbus.service.method('org.winix.Copy1',in_signature='',out_signature='i')
        def PresentationProtocol(self):return 2
    owner=dbus.service.BusName('org.winix.Copy',bus)
    legacy=Legacy(bus,'/WinixCopy');GLib.MainLoop().run();raise SystemExit()
config=Path(os.environ['XDG_CONFIG_HOME'])/'winixcopyrc'
config.write_text('[Integration]\nEnabled=true\n[Logs]\nEnabled=false\n[Window]\nAutoClose=false\n')

def wait(test):
    end=time.monotonic()+15
    while time.monotonic()<end:
        try:
            value=test()
            if value:return value
        except dbus.DBusException:pass
        time.sleep(.03)
    raise AssertionError('Overflow/fallback condition timed out')

def api():return dbus.Interface(bus.get_object('org.winix.Copy','/WinixCopy'),'org.winix.Copy1')
def status():return json.loads(api().Status())

with tempfile.TemporaryDirectory(prefix='winixcopy-overflow-qml-') as temporary:
    qml=Path(temporary)/'Harness.qml'
    qml.write_text('''import QtQuick
import org.kde.notificationmanager as N
import "'''+(build/'plasma').as_uri()+'''" as C
QtObject {
 property QtObject forwarder: C.Forwarder {}
 readonly property bool active: forwarder.active
 readonly property int count: forwarder.count
 property QtObject nativeModel: N.Notifications {
   showNotifications: false; showJobs: !forwarder.active
   showExpired: false; showDismissed: false
   groupMode: N.Notifications.GroupDisabled
 }
 readonly property int nativeCount: nativeModel.count
 readonly property string report: JSON.stringify({showJobs:nativeModel.showJobs,
   notifiedCount:nativeModel.count,nativeRows:nativeModel.rowCount()})
}''')
    processes=[]
    with (Path(temporary)/'processes.log').open('w') as log:
        try:
            legacy=subprocess.Popen([sys.executable,__file__,str(build),'--inner','--legacy'],stdout=log,stderr=log)
            processes.append(legacy);wait(lambda:bus.name_has_owner('org.winix.Copy'))
            processes.append(subprocess.Popen([build/'winixcopy-bridge-host',qml],stdout=log,stderr=log))
            wait(lambda:bus.name_has_owner('org.winix.CopyTestBridge'))
            host=dbus.Interface(bus.get_object('org.winix.CopyTestBridge','/Host'),'org.winix.CopyTestBridge1')
            def bridge():
                value=json.loads(host.Status())
                # Plasma 6.3 can omit countChanged when reattaching a populated
                # source. Check the rows consumed by the native view itself.
                value['nativeCount']=json.loads(host.Inspect())['nativeRows']
                return value
            server=dbus.Interface(bus.get_object('org.kde.JobViewServer','/JobViewServer'),'org.kde.JobViewServerV2')
            path=server.requestView('org.kde.ark',dbus.Int32(3),dbus.Dictionary({'immediate':True,'title':'Legacy guard'},signature='sv'))
            old_view=dbus.Interface(bus.get_object('org.kde.JobViewServer',path),'org.kde.JobViewV3')
            old_view.update(dbus.Dictionary({'percent':dbus.UInt32(10)},signature='sv'))
            wait(lambda:bridge()['nativeCount']==1);assert not bridge()['active']
            old_view.terminate(dbus.UInt32(1),'',dbus.Dictionary({},signature='sv'))
            wait(lambda:bridge()['nativeCount']==0)
            legacy.terminate();legacy.wait(timeout=4);wait(lambda:not bus.name_has_owner('org.winix.Copy'))
            processes.append(subprocess.Popen([build/'winix-copy','--background'],stdout=log,stderr=log))
            wait(lambda:bridge()['active'])
            print('PASS a legacy protocol-2 viewer leaves native progress visible',flush=True)
            views=[];view_paths=[]
            for number in range(129):
                path=server.requestView('org.kde.ark',dbus.Int32(3),dbus.Dictionary({'immediate':True,'title':f'Overflow {number}'},signature='sv'))
                view=dbus.Interface(bus.get_object('org.kde.JobViewServer',path),'org.kde.JobViewV3')
                view.update(dbus.Dictionary({'percent':dbus.UInt32(10)},signature='sv'));views.append(view);view_paths.append(path)
            wait(lambda:not bridge()['active'] and bridge()['nativeCount']==129)
            wait(lambda:status().get('nativeFallback') and len(status()['jobs'])<=128 and not status()['visible'])
            # Paused native jobs also consume presentation slots. Retry must
            # leave native progress visible while capacity is still exceeded.
            for number in range(20):
                paused=dbus.Interface(bus.get_object('org.kde.JobViewServer',
                    view_paths[number]),'org.kde.JobViewV2')
                paused.setSuspended(True)
            time.sleep(1.8);assert not bridge()['active'] and bridge()['nativeCount']==129
            for view in views[:20]:view.terminate(dbus.UInt32(1),'',dbus.Dictionary({},signature='sv'))
            wait(lambda:bridge()['active'] and bridge()['nativeCount']==0 and len(status()['jobs'])==109)
            assert not status()['nativeFallback']
            print('PASS 129 active jobs retain native progress; reducing to 109 resumes automatically',flush=True)
        except Exception:
            if 'bridge' in globals():
                print('Bridge state:',bridge(),file=sys.stderr)
                print('Native model:',host.Inspect(),file=sys.stderr)
                if bus.name_has_owner('org.winix.Copy'):
                    current=status();print('Viewer state:',{key:current.get(key) for key in ('enabled','nativeFallback','presentationProtocolVersion','visible')},'jobs',len(current.get('jobs',[])),file=sys.stderr)
            log.flush();print((Path(temporary)/'processes.log').read_text(),file=sys.stderr);raise
        finally:
            for process in reversed(processes):
                if process.poll() is None:process.terminate()
                try:process.wait(timeout=4)
                except subprocess.TimeoutExpired:process.kill();process.wait()
