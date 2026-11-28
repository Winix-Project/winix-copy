#!/usr/bin/python3
"""Opt-in live KWin/Wayland test with a temporary uinput mouse.

Moves the pointer to a dedicated demo window, then restores its position. Uses
only the standard library and the existing user's /dev/uinput access.
"""
import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib
import fcntl
import json
import os
from pathlib import Path
import signal
import struct
import subprocess
import sys
import tempfile
import time

DBusGMainLoop(set_as_default=True)
bus=dbus.SessionBus();loop=GLib.MainLoop();reply={};serial=0;target_pid=0
name=dbus.service.BusName('org.winix.ResizeProbe',bus)
class Probe(dbus.service.Object):
    @dbus.service.method('org.winix.ResizeProbe1',in_signature='s',out_signature='')
    def Report(self,text):reply.update(json.loads(text));loop.quit()
callback=Probe(bus,'/Probe')
manager=dbus.Interface(bus.get_object('org.kde.KWin','/Scripting'),'org.kde.kwin.Scripting')
project=Path(__file__).resolve().parent.parent;report={};device=None;producer=None
with tempfile.TemporaryDirectory(prefix='winixcopy-native-resize-') as temporary:
    root=Path(temporary)
    def probe(activate=False):
        global serial
        serial+=1;reply.clear();script_name='winixcopy-resize-'+str(serial);script=root/'probe.js'
        script.write_text('''let result={windows:[],cursor:{x:workspace.cursorPos.x,y:workspace.cursorPos.y}};
for(const w of workspace.windowList()) {
  if(PID ? Number(w.pid)!==PID : String(w.resourceClass)!=="org.winix.Copy")continue;
  if(ACTIVATE)workspace.activeWindow=w;
  const g=w.frameGeometry;const a=w.output.geometry;
  result.windows.push({pid:Number(w.pid),x:g.x,y:g.y,width:g.width,height:g.height,maximized:w.maximizeMode,resizeable:w.resizeable,screen:{x:a.x,y:a.y,width:a.width,height:a.height}});
}
callDBus("org.winix.ResizeProbe","/Probe","org.winix.ResizeProbe1","Report",JSON.stringify(result));
'''.replace('PID',str(target_pid)).replace('ACTIVATE','true' if activate else 'false'))
        sid=bus.call_blocking('org.kde.KWin','/Scripting','org.kde.kwin.Scripting','loadScript','ss',(str(script),script_name))
        try:
            dbus.Interface(bus.get_object('org.kde.KWin',f'/Scripting/Script{sid}'),'org.kde.kwin.Script').run()
            timeout=GLib.timeout_add(4000,lambda:loop.quit() or False);loop.run()
            if reply:GLib.source_remove(timeout)
            assert reply,'KWin probe timed out'
            return dict(reply)
        finally:manager.unloadScript(script_name)
    def emit(kind,code,value):os.write(device,struct.pack('llHHi',0,0,kind,code,value))
    def motion(dx,dy):
        emit(2,0,int(dx));emit(2,1,int(dy));emit(0,0,0);time.sleep(.08)
    def move_to(x,y):
        for _ in range(40):
            current=probe()['cursor'];dx=x-current['x'];dy=y-current['y']
            if abs(dx)<3 and abs(dy)<3:return
            motion(max(-80,min(80,dx*.4)) if abs(dx)>=3 else 0,max(-80,min(80,dy*.4)) if abs(dy)>=3 else 0)
        raise AssertionError(('Pointer did not reach the demo window',x,y,current,report))
    def button(down):emit(1,272,int(down));emit(0,0,0);time.sleep(.12)
    def click(x,y):move_to(x,y);button(True);button(False);time.sleep(.35)
    def standard_size(window,height=350):
        # Fractional scaling can round compositor geometry by one device pixel.
        return abs(window['width']-450)<1 and abs(window['height']-height)<1
    initial=probe();old_pids={w['pid'] for w in initial['windows']};old_cursor=initial['cursor']
    try:
        device=os.open('/dev/uinput',os.O_WRONLY|os.O_NONBLOCK)
        for kind in (0,1,2):fcntl.ioctl(device,0x40045564,kind)
        fcntl.ioctl(device,0x40045565,272)
        for code in (0,1):fcntl.ioctl(device,0x40045566,code)
        os.write(device,struct.pack('80sHHHHI',b'WinixCopy temporary resize verification',3,0x1234,0x5678,1,0)+bytes(1024));fcntl.ioctl(device,0x5501)
        (root/'winixcopyrc').write_text('[Window]\nNormalGeometry=@Rect(180 130 750 540)\nLogsVisible=true\n')
        env=os.environ|{'XDG_CONFIG_HOME':str(root),'QT_QPA_PLATFORM':'wayland'}
        with (root/'viewer.log').open('w') as log:
            producer=subprocess.Popen(['dbus-run-session','--',str(Path(sys.argv[1]).resolve()),'--demo','--standalone'],env=env,stdout=log,stderr=log,start_new_session=True)
            deadline=time.monotonic()+8
            while time.monotonic()<deadline:
                found=[w for w in probe()['windows'] if w['pid'] not in old_pids]
                if found:break
                time.sleep(.15)
            assert found,'Demo window did not appear'
            target_pid=found[0]['pid'];g=probe(True)['windows'][0];time.sleep(.3);report['initial']=g
            assert standard_size(g) and not g['resizeable'],g
            click(g['x']+g['width']-69,g['y']+15);locked=probe()['windows'][0]
            assert locked['maximized']==0 and standard_size(locked),locked
            move_to(g['x']+g['width']-5,g['y']+g['height']//2);button(True)
            for _ in range(4):motion(25,0)
            button(False);locked=probe()['windows'][0]
            assert standard_size(locked),locked;report['closedLogsEdgeBlocked']=locked
            click(g['x']+g['width']-55,g['y']+329);g=probe()['windows'][0]
            assert g['resizeable'] and g['height']>350,g;report['logsOpen']=g
            click(g['x']+g['width']-69,g['y']+15);g=probe()['windows'][0];assert g['maximized']==3,g;report['maximized']=g
            click(g['x']+g['width']-69,g['y']+15);g=probe()['windows'][0];assert g['maximized']==0 and g['width']<g['screen']['width'] and g['height']<g['screen']['height'],g;report['restored']=g
            move_to(g['x']+g['width']//2,g['y']+g['height']-4);button(True)
            for _ in range(2):motion(0,20)
            button(False);log_taller=probe()['windows'][0]
            assert log_taller['height']>g['height']+20,(g,log_taller);report['integratedLogEdge']=log_taller;g=log_taller
            move_to(g['x']+g['width']-5,g['y']+g['height']//2);button(True)
            for _ in range(4):motion(25,0)
            button(False);wider=probe()['windows'][0];assert wider['width']>g['width']+20,(g,wider);report['rightEdge']=wider
            # The center-bottom handle resizes this operation's log; use the
            # window's bottom-right grip to test outer-frame enlargement.
            move_to(wider['x']+wider['width']-3,wider['y']+wider['height']-3);button(True)
            for _ in range(3):motion(0,20)
            button(False);taller=probe()['windows'][0];assert taller['height']>wider['height']+15,(wider,taller);report['bottomEdge']=taller
            assert taller['resizeable']
            click(taller['x']+taller['width']-55,taller['y']+329);g=probe()['windows'][0]
            assert abs(g['width']-taller['width'])<1 and abs(g['height']-350)<1 and g['resizeable'],(taller,g);report['hideAfterResize']=g
            click(g['x']+g['width']-55,g['y']+329);g=probe()['windows'][0]
            click(g['x']+g['width']-69,g['y']+15);g=probe()['windows'][0];assert g['maximized']==3,g
            click(g['x']+g['width']-55,g['y']+329);g=probe()['windows'][0]
            assert g['maximized']==0 and abs(g['height']-350)<1 and abs(g['width']-taller['width'])<1,g;report['hideAfterMaximize']=g
            click(g['x']+85,g['y']+329);g=probe()['windows'][0]
            assert g['maximized']==0 and abs(g['height']-168)<1,g;report['collapsed']=g
            click(g['x']+85,g['y']+147);g=probe()['windows'][0]
            assert g['maximized']==0 and abs(g['height']-350)<1,g;report['expanded']=g
            report['passed']=True
            output=Path(sys.argv[2]).resolve() if len(sys.argv)>2 else project/'qa/log-window-sizing-20261120/native-resize.json'
            output.parent.mkdir(parents=True,exist_ok=True);output.write_text(json.dumps(report,indent=2)+'\n')
            print(json.dumps(report))
    finally:
        if device is not None:
            button(False)
        if producer is not None:
            os.killpg(producer.pid,signal.SIGTERM);producer.wait(timeout=5)
        if device is not None:
            try:move_to(old_cursor['x'],old_cursor['y'])
            finally:fcntl.ioctl(device,0x5502);os.close(device)
