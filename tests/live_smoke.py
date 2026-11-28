#!/usr/bin/python3
"""Opt-in live Wayland/X11 check; copies only generated temporary files."""
import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib
import hashlib
import http.server
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import time

project=Path(__file__).resolve().parent.parent
qa=project/"qa";qa.mkdir(exist_ok=True)
DBusGMainLoop(set_as_default=True)
session=dbus.SessionBus()
viewer=dbus.Interface(session.get_object("org.winix.Copy","/WinixCopy"),"org.winix.Copy1")
initial=json.loads(viewer.Status())
if initial["jobs"]:raise SystemExit("Live smoke test requires an idle WinixCopy window; no user operation was changed.")
loop=GLib.MainLoop();report={}
class Probe(dbus.service.Object):
    @dbus.service.method("org.winix.Probe1",in_signature="s",out_signature="")
    def Report(self,text):
        report.update(json.loads(text));loop.quit()
name=dbus.service.BusName("org.winix.Probe",session)
probe=Probe(session,"/Probe")
body=os.urandom(4*1024*1024)
class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self,*args):pass
    def do_GET(self):
        self.send_response(200);self.send_header("Content-Length",str(len(body)));self.end_headers()
        try:
            for offset in range(0,len(body),32768):
                self.wfile.write(body[offset:offset+32768]);self.wfile.flush();time.sleep(.08)
        except (BrokenPipeError,ConnectionResetError):pass
server=http.server.ThreadingHTTPServer(("127.0.0.1",0),Handler);server.daemon_threads=True
threading.Thread(target=server.serve_forever,daemon=True).start()
manager=dbus.Interface(session.get_object("org.kde.KWin","/Scripting"),"org.kde.kwin.Scripting")
scriptname="winixcopy-live-verification"
with tempfile.TemporaryDirectory(prefix="winixcopy-live-") as temporary:
    root=Path(temporary);dest=root/"Copied with native KDE.bin"
    with (qa/"live-kio.log").open("w") as log:
        producer=subprocess.Popen(["kioclient","--interactive","copy",f"http://127.0.0.1:{server.server_port}/CopyX-fixture.bin",dest.as_uri()],stdout=log,stderr=log)
        try:
            deadline=time.monotonic()+10
            while time.monotonic()<deadline:
                jobs=json.loads(viewer.Status())["jobs"]
                if jobs and jobs[0].get("processedBytes",0)>0:break
                time.sleep(.15)
            else:raise AssertionError("Live Plasma did not forward native job progress")
            time.sleep(1)
            viewer.SaveScreenshot(str(qa/"winixcopy-wayland.png"))
            js=root/"probe.js"
            js.write_text('''let result = { winixcopy: [], nativeNotificationCount: 0 };
for (const w of workspace.windowList()) {
    if (Number(w.pid) === VIEWER_PID) {
        const g=w.frameGeometry;
        result.winixcopy.push({appId:String(w.resourceClass),caption:String(w.caption),x:g.x,y:g.y,width:g.width,height:g.height,minimized:w.minimized});
    }
    if (w.notification) result.nativeNotificationCount++;
}
callDBus("org.winix.Probe", "/Probe", "org.winix.Probe1", "Report", JSON.stringify(result));
'''.replace("VIEWER_PID", str(initial["pid"])))
            scriptid=session.call_blocking("org.kde.KWin","/Scripting","org.kde.kwin.Scripting","loadScript","ss",(str(js),scriptname))
            script=dbus.Interface(session.get_object("org.kde.KWin",f"/Scripting/Script{scriptid}"),"org.kde.kwin.Script")
            script.run()
            def timeout():loop.quit();return False
            GLib.timeout_add_seconds(5,timeout);loop.run()
            assert report.get("winix-copy"),"KWin did not find the WinixCopy window"
            assert report["winix-copy"][0]["appId"] == initial["desktopFileName"], report
            assert report["winix-copy"][0]["x"]==64 and report["winix-copy"][0]["y"]==64,report
            assert report["nativeNotificationCount"]==0,report
            assert producer.wait(timeout=25)==0
            assert hashlib.sha256(dest.read_bytes()).digest()==hashlib.sha256(body).digest()
            report["sha256"]=hashlib.sha256(body).hexdigest()
            report["transferVerified"]=True
            (qa/"live-results.json").write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n")
            print(json.dumps(report,ensure_ascii=False))
        finally:
            manager.unloadScript(scriptname)
            if producer.poll() is None:producer.terminate();producer.wait(timeout=5)
            server.shutdown()
