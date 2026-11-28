#!/usr/bin/python3
"""Exercise real KIO transfers against a throttled local HTTP fixture on a private bus."""
from kde_commands import QDBUS
import hashlib
import dbus
import http.server
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import threading
import time

if "--inner" not in sys.argv:
    qa=Path(__file__).resolve().parent.parent/"qa";qa.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="winixcopy-session-") as temporary:
        env=os.environ.copy()
        for kind in ["CONFIG","DATA","CACHE","STATE","RUNTIME"]:
            path=Path(temporary)/kind.lower();path.mkdir(mode=0o700)
            env["XDG_"+kind+"_"+("DIR" if kind=="RUNTIME" else "HOME")]=str(path)
        env.update(XDG_DATA_DIRS="/usr/local/share:/usr/share",XDG_CONFIG_DIRS="/etc/xdg",QT_QPA_PLATFORM="offscreen",QT_QUICK_BACKEND="software")
        with (qa/"integration-session.log").open("w") as log:
            result=subprocess.run(["dbus-run-session","--",sys.executable,__file__,sys.argv[1],"--inner"],env=env,stdout=log,stderr=log,timeout=135)
        output=(qa/"integration-session.log").read_text()
        print("\n".join(line for line in output.splitlines() if line.startswith("PASS ")) if result.returncode==0 else output[-8000:])
    raise SystemExit(result.returncode)

build=Path(sys.argv[1]).resolve()
project=Path(__file__).resolve().parent.parent
qa=project/"qa"
qa.mkdir(exist_ok=True)
processes=[]
results=[]

def check(condition,name):
    if not condition: raise AssertionError(name)
    results.append(name)
    print("PASS "+name,flush=True)

def wait_for(fn,timeout=15):
    deadline=time.monotonic()+timeout
    while time.monotonic()<deadline:
        try:
            result=fn()
            if result:return result
        except (ValueError,subprocess.CalledProcessError,KeyError):pass
        time.sleep(.15)
    raise AssertionError("Timed out: "+str(fn)+"; status="+json.dumps(status())+"; processes="+str([(p.args,p.poll()) for p in processes]))

def bus(service,path,method,*args):
    return subprocess.check_output([QDBUS,service,path,method,*map(str,args)],text=True,stderr=subprocess.DEVNULL,timeout=4).strip()

def status():return json.loads(bus("org.winix.Copy","/WinixCopy","org.winix.Copy1.Status"))
def host():return json.loads(bus("org.winix.CopyTestBridge","/Host","org.winix.CopyTestBridge1.Status"))
def set_enabled(v):return bus("org.winix.Copy","/WinixCopy","org.winix.Copy1.SetEnabled",str(v).lower())
def control(token,action):return bus("org.winix.Copy","/WinixCopy","org.winix.Copy1.Control",token,action)

with tempfile.TemporaryDirectory(prefix="winixcopy-tests-") as temporary:
    root=Path(temporary)
    env=os.environ.copy()
    for kind in ["CONFIG","DATA","CACHE","STATE"]:
        path=root/kind.lower();path.mkdir()
        env["XDG_"+kind+"_HOME"]=str(path)
        os.environ["XDG_"+kind+"_HOME"]=str(path)
    env.update(QT_QPA_PLATFORM="offscreen",QT_QUICK_BACKEND="software")
    os.environ.update(QT_QPA_PLATFORM="offscreen",QT_QUICK_BACKEND="software")
    (root/"config/winixcopyrc").write_text("[Integration]\nEnabled=true\n")
    log=(qa/"integration.log").open("w")
    def spawn(args):
        p=subprocess.Popen(list(map(str,args)),env=env,stdout=log,stderr=log)
        processes.append(p)
        return p
    body=(b"WinixCopy real KIO fixture / Arabic: \xd8\xb9\xd8\xb1\xd8\xa8\xd9\x8a\n"*131072)[:4*1024*1024]
    digest=hashlib.sha256(body).hexdigest()
    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self,*args):pass
        def do_GET(self):
            if self.path.startswith("/broken"):
                time.sleep(1.3)
                self.send_error(404,"WinixCopy fixture: source vanished")
                return
            self.send_response(200)
            self.send_header("Content-Length",str(len(body)))
            self.send_header("Content-Type","application/octet-stream")
            self.end_headers()
            try:
                for start in range(0,len(body),32768):
                    self.wfile.write(body[start:start+32768]);self.wfile.flush();time.sleep(.04)
            except (BrokenPipeError,ConnectionResetError):pass
            self.close_connection=True
    server=http.server.ThreadingHTTPServer(("127.0.0.1",0),Handler)
    server.daemon_threads=True
    threading.Thread(target=server.serve_forever,daemon=True).start()
    def transfer(name,path="/data"):
        dest=root/name
        p=spawn(["kioclient","--interactive","copy",f"http://127.0.0.1:{server.server_port}{path}",dest.as_uri()])
        return p,dest
    qml=root/"Harness.qml"
    qml.write_text('''import QtQuick
import org.kde.notificationmanager as N
import "'''+(build/"plasma").as_uri()+'''" as C
QtObject {
  property QtObject forwarder: C.Forwarder {}
  readonly property bool active: forwarder.active
  readonly property int count: forwarder.count
  readonly property int nativeCount: nativeJobs.count
  property QtObject nativeJobs: N.Notifications {
    showJobs: !forwarder.active
    showNotifications: false
    showExpired: false
    showDismissed: false
    groupMode: N.Notifications.GroupDisabled
  }
}
''')
    try:
        viewer=spawn([build/"winix-copy","--background"])
        bridge=spawn([build/"winixcopy-bridge-host",qml])
        wait_for(lambda:host()["active"])
        check(viewer.poll() is None and bridge.poll() is None,"standalone viewer and Plasma bridge start without WinixExplorer")
        p,dest=transfer("successful.bin")
        job=wait_for(lambda:next((j for j in status()["jobs"] if j["state"]=="running" and j.get("processedBytes",0)>0),None))
        token=job["token"]
        check(status()["visible"],"real KIO progress opens WinixCopy automatically")
        check(host()["nativeCount"]==0,"native progress model is suppressed while WinixCopy is active")
        time.sleep(1.0)
        bus("org.winix.Copy","/WinixCopy","org.winix.Copy1.SaveScreenshot",str(qa/"real-transfer.png"))
        if job["suspendable"]:
            check(control(token,"pause")=="true","pause command accepted")
            wait_for(lambda:any(j["state"]=="paused" for j in status()["jobs"]))
            control(token,"resume")
            wait_for(lambda:any(j["state"]=="running" for j in status()["jobs"]))
            check(True,"pause and resume round-trip through the original KIO job")
        bus("org.winix.Copy","/WinixCopy","org.winix.Copy1.Hide")
        check(not status()["visible"],"explicit Hide hides the progress window without cancelling transfer")
        check(bus("org.winix.Copy","/WinixCopy","org.winix.Copy1.ActivateNewOperation",token,"untrusted-token")=="false" and not status()["visible"],"only the trusted bridge can activate a new operation")
        check(p.wait(timeout=25)==0,"real transfer completes with the progress window hidden")
        check(dest.exists() and hashlib.sha256(dest.read_bytes()).hexdigest()==digest,"copied contents match the source SHA-256")
        wait_for(lambda:not status()["jobs"],timeout=10)
        check(True,"successful job disappears once and is not recreated from history")
        p,dest=transfer("toggle.bin")
        wait_for(lambda:bool(status()["jobs"]))
        set_enabled(False)
        wait_for(lambda:not host()["active"] and host()["nativeCount"]>0)
        check(True,"disable restores native progress for an already running job")
        set_enabled(True)
        wait_for(lambda:host()["active"] and host()["nativeCount"]==0 and bool(status()["jobs"]))
        check(True,"enable reattaches without starting a second file operation")
        check(p.wait(timeout=25)==0 and hashlib.sha256(dest.read_bytes()).hexdigest()==digest,"toggle preserves transfer contents")
        wait_for(lambda:not status()["jobs"],timeout=10)
        p,dest=transfer("cancelled.bin")
        job=wait_for(lambda:next(iter(status()["jobs"]),None))
        check(control(job["token"],"cancel")=="true","cancel command accepted")
        check(p.wait(timeout=10)!=0,"cancel reaches the original KIO operation")
        wait_for(lambda:not status()["jobs"])
        check(not status()["visible"],"native cancellation clears the last operation without an error card")
        first,first_dest=transfer("cancel-concurrent.bin")
        first_job=wait_for(lambda:next((j for j in status()["jobs"] if j["state"]=="running"),None))
        second,second_dest=transfer("surviving-concurrent.bin")
        second_job=wait_for(lambda:next((j for j in status()["jobs"] if j["state"]=="running" and j["token"]!=first_job["token"]),None))
        check(control(first_job["token"],"cancel")=="true","one of two native operations accepts cancellation")
        check(first.wait(timeout=10)!=0,"the selected concurrent native operation actually stops")
        wait_for(lambda:all(j["token"]!=first_job["token"] for j in status()["jobs"]))
        check(status()["visible"] and any(j["token"]==second_job["token"] for j in status()["jobs"]),"the other native operation retains its card and visible window")
        check(second.wait(timeout=25)==0 and hashlib.sha256(second_dest.read_bytes()).hexdigest()==digest,"the uncancelled concurrent operation completes with matching SHA-256")
        wait_for(lambda:not status()["jobs"])
        p,dest=transfer("viewer-crash.bin")
        wait_for(lambda:any(j["state"]=="running" for j in status()["jobs"]))
        viewer.kill();viewer.wait(timeout=5)
        wait_for(lambda:not host()["active"] and host()["nativeCount"]>0)
        check(True,"viewer crash restores native progress instead of losing the operation")
        check(p.wait(timeout=25)==0 and hashlib.sha256(dest.read_bytes()).hexdigest()==digest,"KIO copy survives WinixCopy process termination with matching SHA-256")
        viewer=spawn([build/"winix-copy","--background"])
        wait_for(lambda:host()["active"])
        check(not status()["jobs"],"restarting viewer does not reopen completed history")
        # Native error dialogs remain native. Noninteractive mode avoids waiting for user acknowledgement.
        p=spawn(["kioclient","--noninteractive","copy",f"http://127.0.0.1:{server.server_port}/broken",(root/"broken.bin").as_uri()])
        check(p.wait(timeout=15)!=0,"a missing remote source remains a native KIO failure")
        # Independently exercise the progress server's documented terminal-error protocol.
        db=dbus.SessionBus()
        api=dbus.Interface(db.get_object("org.kde.JobViewServer","/JobViewServer"),"org.kde.JobViewServerV2")
        view_path=api.requestView("org.winix.Copy",dbus.Int32(3),dbus.Dictionary({"immediate":True},signature="sv"))
        view=dbus.Interface(db.get_object("org.kde.JobViewServer",view_path),"org.kde.JobViewV3")
        view.update(dbus.Dictionary({"title":"WinixCopy error protocol fixture","totalBytes":dbus.UInt64(1024),"processedBytes":dbus.UInt64(256),"percent":dbus.UInt32(25)},signature="sv"))
        wait_for(lambda:any(j["summary"]=="WinixCopy error protocol fixture" for j in status()["jobs"]))
        view.terminate(dbus.UInt32(5),"Permission denied (WinixCopy protocol fixture)",dbus.Dictionary({},signature="sv"))
        wait_for(lambda:any(j["state"]=="stopped" and j["error"]==5 for j in status()["jobs"]),timeout=8)
        check(True,"terminal error protocol stays visible and is not reported as success")
        malformed=bus("org.winix.Copy","/WinixCopy","org.winix.Copy1.Update","bad","{}")
        check(malformed=="false","untrusted D-Bus job injection is rejected")
        # Source generator and destination processing are unchanged: exercise native local move.
        src=root/"local source عربي.txt";src.write_bytes(body[:32768]);target=root/"local destination.txt"
        m=spawn(["kioclient","--noninteractive","move",src.as_uri(),target.as_uri()])
        check(m.wait(timeout=10)==0 and not src.exists() and target.read_bytes()==body[:32768],"native local move with spaces and Arabic names remains correct")
        (qa/"results.json").write_text(json.dumps({"passed":results,"count":len(results)},ensure_ascii=False,indent=2)+"\n")
    finally:
        server.shutdown()
        for proc in reversed(processes):
            if proc.poll() is None:
                proc.terminate()
                try:proc.wait(timeout=3)
                except subprocess.TimeoutExpired:proc.kill();proc.wait()
        log.close()
