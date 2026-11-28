#!/usr/bin/python3
"""Check taskbar identity and reversible per-app badge settings on a private bus."""
from kde_commands import QDBUS
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

project = Path(__file__).resolve().parent.parent
build = Path(sys.argv[1]).resolve()
if "--inner" not in sys.argv:
    with tempfile.TemporaryDirectory(prefix="winixcopy-desktop-") as temporary:
        env = os.environ.copy()
        root = Path(temporary)
        for kind in ("CONFIG", "DATA", "CACHE", "STATE", "RUNTIME"):
            directory = root/kind.lower()
            directory.mkdir(mode=0o700)
            env["XDG_"+kind+ ("_DIR" if kind == "RUNTIME" else "_HOME")] = str(directory)
        env.update(XDG_CONFIG_DIRS=str(root/"config"), XDG_DATA_DIRS="/usr/local/share:/usr/share",
                   QT_QPA_PLATFORM="offscreen", QT_QPA_PLATFORMTHEME="kde", QT_QUICK_BACKEND="software")
        # This identity/badge fixture does not exercise desktop portals. Do not
        # activate a real portal/FUSE daemon on a short-lived private session.
        services=root/"data/dbus-1/services"
        services.mkdir(parents=True)
        (services/"org.freedesktop.portal.Desktop.service").write_text(
            "[D-BUS Service]\nName=org.freedesktop.portal.Desktop\nExec=/bin/false\n")
        try:
            result=subprocess.run(["dbus-run-session", "--", sys.executable, __file__, str(build), "--inner"], env=env).returncode
        finally:
            # KDE's theme can activate a document portal on the private bus.
            # Detach only this fixture's FUSE mount before deleting its runtime.
            subprocess.run(["fusermount3", "-uz", str(root/"runtime/doc")],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,timeout=5)
        raise SystemExit(result)

data = Path(os.environ["XDG_DATA_HOME"])
config = Path(os.environ["XDG_CONFIG_HOME"])
host = "org.winix.Explorer"
key = ["--file", "plasmanotifyrc", "--group", "Applications", "--group", host, "--key", "ShowBadges"]
(config/"winixcopyrc").write_text("[Integration]\nEnabled=true\n")
(config/"kdeglobals").write_text("[Icons]\nTheme=hicolor\n")
(config/"plasmanotifyrc").write_text("[Applications][org.winix.Other]\nShowBadges=true\n\n[Applications]["+host+"]\nShowPopups=false\n")

def badge():
    return subprocess.check_output(["kreadconfig6", *key, "--default", "absent"], text=True).strip()

def integrate(action):
    subprocess.run([sys.executable, str(project/"tools/winix-copy-integration"), action, "--bridge", str(build/"plasma")], check=True)

def identity(expected, *args):
    with tempfile.TemporaryFile(mode="w+") as log:
        viewer = subprocess.Popen([str(build/"winix-copy"), "--demo", *args], stdout=log, stderr=log)
        try:
            deadline = time.monotonic()+8
            while time.monotonic() < deadline:
                reply = subprocess.run([QDBUS, "org.winix.Copy", "/WinixCopy", "org.winix.Copy1.Status"], text=True, capture_output=True)
                if reply.returncode == 0:
                    status = json.loads(reply.stdout)
                    break
                if viewer.poll() is not None:
                    log.seek(0)
                    raise AssertionError(log.read())
                time.sleep(.1)
            else:
                raise AssertionError("viewer did not start")
            assert status["desktopFileName"] == expected, status
            assert status["visible"] and status["jobs"] and status["enabled"], status
            if expected == host:
                assert status["windowIcon"] == host, status
            print("PASS viewer identity", expected, *args, flush=True)
        finally:
            viewer.terminate()
            viewer.wait(timeout=5)

identity("org.winix.Copy")
integrate("install")
assert badge() == "absent"
print("PASS standalone installation needs no WinixExplorer and changes no host badge", flush=True)

applications = data/"applications"
applications.mkdir()
(applications/(host+".desktop")).write_text("[Desktop Entry]\nType=Application\nName=WinixExplorer\nExec=true\nIcon="+host+"\n")
icons = data/"icons/hicolor/scalable/apps"
icons.mkdir(parents=True)
(data/"icons/hicolor/index.theme").write_text("[Icon Theme]\nName=Hicolor\nDirectories=scalable/apps\n\n[scalable/apps]\nSize=48\nType=Scalable\nMinSize=1\nMaxSize=512\nContext=Applications\n")
shutil.copyfile(project/"assets/org.winix.Copy.svg", icons/(host+".svg"))
identity(host)
identity("org.winix.Copy", "--standalone")

saved = data/"winixcopy/winixexplorer-badge.json"
watcher = subprocess.Popen([str(build/"winixcopy-config-notification-test")], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
try:
    assert watcher.stdout.readline().strip() == "READY"
    integrate("install")
    output, errors = watcher.communicate(timeout=8)
    assert watcher.returncode == 0, (watcher.returncode, output, errors)
    print(output.strip(), flush=True)
finally:
    if watcher.poll() is None:
        watcher.terminate()
        watcher.wait(timeout=3)
assert badge() == "false"
first = saved.read_bytes()
integrate("install")
assert saved.read_bytes() == first
assert json.loads(first)["previous"] == "__winixcopy_absent__"
integrate("remove")
assert badge() == "absent" and not saved.exists()
print("PASS upgrade hides the host badge, repeated install keeps original state, removal restores an absent key", flush=True)

for previous in ("true", "false"):
    subprocess.run(["kwriteconfig6", *key, previous], check=True)
    integrate("install")
    assert badge() == "false"
    integrate("remove")
    assert badge() == previous
print("PASS removal restores both pre-existing enabled and disabled badge preferences", flush=True)

integrate("install")
subprocess.run(["kwriteconfig6", *key, "true"], check=True)
integrate("remove")
assert badge() == "true"
assert "[Applications][org.winix.Other]\nShowBadges=true" in (config/"plasmanotifyrc").read_text()
assert subprocess.check_output(["kreadconfig6", "--file", "plasmanotifyrc", "--group", "Applications", "--group", host, "--key", "ShowPopups"], text=True).strip() == "false"
print("PASS later user preference and unrelated app/notification settings survive removal", flush=True)
