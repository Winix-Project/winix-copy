#!/usr/bin/python3
"""Load the generated complete Plasma applet on a private session bus."""
from kde_commands import QDBUS
from x11_session import x11_environment
import json
import os
import re
from pathlib import Path
import subprocess
import sys
import tempfile
import time

if "--inner" not in sys.argv:
    qa=Path(__file__).resolve().parent.parent/"qa";qa.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="winixcopy-applet-session-") as temporary:
        env=os.environ.copy()
        for kind in ["CONFIG","DATA","CACHE","STATE","RUNTIME"]:
            path=Path(temporary)/kind.lower();path.mkdir(mode=0o700)
            env["XDG_"+kind+"_"+("DIR" if kind=="RUNTIME" else "HOME")]=str(path)
        env.update(XDG_DATA_DIRS="/usr/local/share:/usr/share",XDG_CONFIG_DIRS="/etc/xdg",QT_QPA_PLATFORM="offscreen",QT_QUICK_BACKEND="software",QT_FORCE_STDERR_LOGGING="1")
        with (qa/"plasma-session.log").open("w") as log:
            # Plasma 6.2 Theme requires a real XCB connection; offscreen is insufficient.
            with x11_environment(env) as x11_env:
                result=subprocess.run(["dbus-run-session","--",sys.executable,__file__,sys.argv[1],"--inner"],env=x11_env,stdout=log,stderr=log,timeout=55)
    if result.returncode==0:
        print("PASS complete notification applet loads WinixCopy; native popup/history filters are scoped to the user overlay")
    else:print((qa/"plasma-session.log").read_text()[-6000:])
    raise SystemExit(result.returncode)
build=Path(sys.argv[1]).resolve()
project=Path(__file__).resolve().parent.parent
qa=project/"qa";qa.mkdir(exist_ok=True)
processes=[]
with tempfile.TemporaryDirectory(prefix="winixcopy-applet-") as temporary:
    root=Path(temporary);env=os.environ.copy()
    for kind in ["CONFIG","DATA","CACHE","STATE"]:
        path=root/kind.lower();path.mkdir();env["XDG_"+kind+"_HOME"]=str(path)
    env.update(QT_QUICK_BACKEND="software")
    runtime=root/"runtime";runtime.mkdir(mode=0o700);env["XDG_RUNTIME_DIR"]=str(runtime)
    env.update(QT_NO_XDG_DESKTOP_PORTAL="1",NO_AT_BRIDGE="1",QT_ACCESSIBILITY="0")
    (root/"config/winixcopyrc").write_text("[Integration]\nEnabled=true\n")
    overlay=root/"data/plasma/plasmoids/org.kde.plasma.notifications"
    overlay.parent.mkdir(parents=True)
    subprocess.run([sys.executable,str(project/"tools/winix-copy-integration"),"stage","--bridge",str(build/"plasma"),"--output",str(overlay)],check=True,env=env)
    globals_text=(overlay/"contents/ui/global/Globals.qml").read_text()
    main_text=(overlay/"contents/ui/main.qml").read_text()
    assert len(re.findall(r'showJobs: (?:globals\.)?notificationSettings\.jobsInNotifications && !globals\.winixcopyActive', globals_text))==1
    assert len(re.findall(r'showJobs: notificationSettings\.jobsInNotifications && !(?:Notifications\.)?Globals\.winixcopyActive', main_text))==1
    with (qa/"plasma-applet.log").open("w") as log:
        try:
            for args in [[build/"winix-copy","--background"],["plasmawindowed","org.kde.plasma.notifications"]]:
                processes.append(subprocess.Popen(list(map(str,args)),env=env,stdout=log,stderr=log))
            deadline=time.monotonic()+30
            while time.monotonic()<deadline:
                result=subprocess.run([QDBUS,"org.winix.CopyPlasmaBridge"],env=env,text=True,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
                if result.returncode==0:break
                if processes[1].poll() is not None:raise RuntimeError("Full applet host exited; see qa/plasma-applet.log")
                time.sleep(.2)
            else:raise RuntimeError("WinixCopy bridge did not load from the complete applet: " + (qa/"plasma-applet.log").read_text()[-6000:])
            time.sleep(1)
            assert all(p.poll() is None for p in processes)
            print("PASS complete installed notification applet loads the WinixCopy extension on an isolated Plasma host")
            print("PASS native popup and history job filters are changed only in the generated user overlay")
        finally:
            for proc in reversed(processes):
                if proc.poll() is None:
                    proc.terminate()
                    try:proc.wait(timeout=3)
                    except subprocess.TimeoutExpired:proc.kill();proc.wait()
