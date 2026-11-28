#!/usr/bin/python3
"""Native cancellation on window close and viewer CPU during pause/hide.

All operations use generated files and an isolated D-Bus/XDG session. The CPU
probe reads /proc counters for the viewer alone, expressed per logical CPU.
"""
import argparse
import dbus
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
import zipfile

parser = argparse.ArgumentParser()
parser.add_argument("build", type=Path)
parser.add_argument("core", type=Path)
parser.add_argument("widgets", type=Path)
parser.add_argument("report", type=Path)
parser.add_argument("--viewer", type=Path)
parser.add_argument("--cpu-only", action="store_true")
parser.add_argument("--inner", action="store_true")
a = parser.parse_args()
build, core, widgets = (p.resolve() for p in (a.build, a.core, a.widgets))
qa = a.report.resolve().parent
qa.mkdir(parents=True, exist_ok=True)
if not a.inner:
    with tempfile.TemporaryDirectory(prefix="winixcopy-close-session-") as temporary:
        env = os.environ.copy()
        for kind in ("CONFIG", "DATA", "STATE", "CACHE", "RUNTIME"):
            folder = Path(temporary) / kind.lower()
            folder.mkdir(mode=0o700)
            env["XDG_" + kind + ("_DIR" if kind == "RUNTIME" else "_HOME")] = str(folder)
        env.update(QT_QPA_PLATFORM=env.get("WINIXCOPY_TEST_PLATFORM", "offscreen"),
                   QT_QUICK_BACKEND="software", QT_LOGGING_RULES="*.debug=false",
                   XDG_DATA_DIRS="/usr/local/share:/usr/share", XDG_CONFIG_DIRS="/etc/xdg")
        with a.report.with_suffix(".log").open("w") as output:
            result = subprocess.run(["dbus-run-session", "--", os.sys.executable,
                                     __file__, *os.sys.argv[1:], "--inner"],
                                    env=env, stdout=output, stderr=output, timeout=160)
        print(a.report.with_suffix(".log").read_text()[-6000:])
    raise SystemExit(result.returncode)

session = dbus.SessionBus()
processes, cases, cpu = [], [], {}
output = a.report.with_suffix(".processes.log").open("w")


def wait(fn, seconds=12):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        try:
            value = fn()
            if value:
                return value
        except (dbus.DBusException, KeyError):
            pass
        time.sleep(.01)
    raise AssertionError("Timed out waiting for " + str(fn))


def spawn(args, env, pipe=False, cwd=None):
    process = subprocess.Popen(list(map(str, args)), env=env, cwd=cwd,
                               stdout=subprocess.PIPE if pipe else output,
                               stderr=output, text=pipe)
    processes.append(process)
    return process


def status():
    return json.loads(api.Status())


def active():
    return [j for j in status()["jobs"] if j["state"] != "stopped"]


def ticks(pid):
    fields = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
    return int(fields[11]) + int(fields[12])


def measure(name):
    time.sleep(.25)
    pid = status()["pid"]
    first, start = ticks(pid), time.monotonic()
    time.sleep(1.0)
    elapsed = time.monotonic() - start
    cpu[name] = round(100 * (ticks(pid) - first) / os.sysconf("SC_CLK_TCK") / elapsed, 2)
    print("CPU", name, cpu[name], flush=True)


try:
    with tempfile.TemporaryDirectory(prefix="winixcopy-close-files-") as temporary:
        root = Path(temporary)
        env = os.environ | {"WINIXCOPY_LOG_DIRECTORY": str(root / "logs")}
        captured = env | {"LD_LIBRARY_PATH": str(core) + ":" + str(widgets)}
        (Path(env["XDG_CONFIG_HOME"]) / "winixcopyrc").write_text("[Integration]\nEnabled=true\n")
        qml = root / "Harness.qml"
        qml.write_text('import QtQuick\nimport "' + (build / "plasma").as_uri() +
                       '" as C\nQtObject {property QtObject forwarder: C.Forwarder {}; '
                       'readonly property bool active: forwarder.active; readonly property int count: forwarder.count}')
        spawn([a.viewer.resolve() if a.viewer else build / "winix-copy", "--background"], env)
        spawn([build / "winixcopy-bridge-host", qml], env)
        wait(lambda: session.name_has_owner("org.winix.Copy") and session.name_has_owner("org.winix.CopyPlasmaBridge") and session.name_has_owner("org.winix.CopyTestBridge"))
        api = dbus.Interface(session.get_object("org.winix.Copy", "/WinixCopy"), "org.winix.Copy1")
        host = dbus.Interface(session.get_object("org.winix.CopyTestBridge", "/Host"), "org.winix.CopyTestBridge1")
        wait(lambda: json.loads(host.Status())["active"])

        payload = os.urandom(4 * 1024 * 1024)

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_HEAD(self):
                self.send_response(200)
                self.send_header("Content-Length", str(len(payload)))
                self.end_headers()

            def do_GET(self):
                self.do_HEAD()
                try:
                    for start in range(0, len(payload), 8192):
                        self.wfile.write(payload[start:start + 8192])
                        self.wfile.flush()
                        time.sleep(.03)
                except (BrokenPipeError, ConnectionResetError):
                    pass

        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        server.daemon_threads = True
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            destination = root / "http-copy.bin"
            process = spawn([build / "winixcopy-capture-driver", "copy",
                             f"http://127.0.0.1:{server.server_port}/data", destination, "--visible"], captured, True)
            job = wait(lambda: next((j for j in active() if j.get("processedBytes", 0) > 0), None))
            token = job["token"]
            measure("running-visible")
            assert api.Control(token, "pause")
            wait(lambda: any(j["state"] == "paused" for j in active()))
            measure("paused-visible")
            api.Hide()
            assert not status()["visible"]
            measure("paused-hidden")
            assert api.Control(token, "resume")
            wait(lambda: any(j["state"] == "running" for j in active()))
            measure("running-hidden")
            assert not status()["visible"]
            api.Show()
            if a.cpu_only:
                assert api.Control(token, "cancel")
            else:
                api.Close()
            stdout, _ = process.communicate(timeout=10)
            result = json.loads(stdout.strip().splitlines()[-1])
            assert result["error"] == 1, result
            wait(lambda: not status()["jobs"])
            assert not status()["visible"]
            measure("idle-hidden")
            cases.append({"operation": "HTTP copy", "nativeError": result["error"], "cancelled": True})
        finally:
            server.shutdown()
            server.server_close()

        if not a.cpu_only:
            source = root / "source"
            source.mkdir()
            for i in range(10000):
                (source / f"{i:05d}.txt").write_text(str(i))

            def cancel(mode, src, dst, paused=False):
                process = spawn([build / "winixcopy-capture-driver", mode, src, dst, "--visible"], captured, True)
                job = wait(lambda: next(iter(active()), None))
                assert job["killable"], (mode, job)
                if paused:
                    assert api.Control(job["token"], "pause")
                    wait(lambda: any(j["state"] == "paused" for j in active()))
                api.Close()
                stdout, _ = process.communicate(timeout=15)
                result = json.loads(stdout.strip().splitlines()[-1])
                assert result["error"] == 1, (mode, result)
                wait(lambda: not status()["jobs"])
                assert not status()["visible"]
                def log_ended():
                    with sqlite3.connect(result["log"]) as db:
                        return db.execute("SELECT active FROM meta").fetchone() == (0,)
                # Native cancellation and durable local publication precede
                # asynchronous SQLite delivery by the separate writer.
                wait(log_ended)
                with sqlite3.connect(result["log"]) as db:
                    assert db.execute("PRAGMA integrity_check").fetchone()[0] == "ok"
                    complete = db.execute("SELECT active,error FROM meta").fetchone()
                    assert complete == (0, 1), (mode, complete)
                cases.append({"operation": mode, "paused": paused, "cancelled": True,
                              "killable": job["killable"], "nativeError": result["error"], "logIntact": True})
                print("PASS", mode, flush=True)

            cancel("copy", source, root / "copy", True)
            cancel("batch-rename", source, "-")
            deleting = root / "deleting"
            shutil.copytree(source, deleting)
            cancel("delete", deleting, "-")
            if Path("/dev/shm").is_dir() and os.stat("/dev/shm").st_dev != root.stat().st_dev:
                with tempfile.TemporaryDirectory(prefix="winixcopy-close-move-", dir="/dev/shm") as other:
                    moving = root / "moving"
                    shutil.copytree(source, moving)
                    cancel("move", moving, other, True)

            # Ark is a separate publisher and uses operation-level logging.
            archive_source = root / "archive-source"
            archive_source.mkdir()
            block = os.urandom(8192)
            for i in range(10000):
                (archive_source / f"{i:05d}.bin").write_bytes(block)

            def ark_cancel(operation, arguments, wait_for_exit=True):
                process = spawn(["ark", *arguments], env, cwd=root)
                job = wait(lambda: next(iter(active()), None))
                assert job["killable"], (operation, job)
                api.Close()
                wait(lambda: not status()["jobs"])
                if wait_for_exit:
                    process.wait(timeout=12)
                with sqlite3.connect(job["logPath"]) as db:
                    assert db.execute("PRAGMA integrity_check").fetchone()[0] == "ok"
                    state = db.execute("SELECT state FROM items").fetchone()[0]
                    assert state == "Cancelled", (operation, state)
                cases.append({"operation": operation, "killable": job["killable"],
                              "publisherExited": process.poll() is not None, "logState": state,
                              "resultSource": "KDE"})
                print("PASS", operation, flush=True)

            ark_cancel("compression", ["--add-to", str(root / "cancelled.zip"), archive_source.name])
            cancelled_archive = root / "cancelled.zip"
            size = cancelled_archive.stat().st_size if cancelled_archive.exists() else None
            time.sleep(.3)
            assert (cancelled_archive.stat().st_size if cancelled_archive.exists() else None) == size
            if cancelled_archive.exists() and zipfile.is_zipfile(cancelled_archive):
                with zipfile.ZipFile(cancelled_archive) as zipped:
                    assert len([p for p in zipped.infolist() if not p.is_dir()]) < 10000
            cases[-1]["outputStopped"] = True
            archive = root / "extract.zip"
            with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_STORED) as zipped:
                for i in range(100000):
                    zipped.writestr(f"many/{i:06d}.bin", b"")
            extracted = root / "extracted"
            extracted.mkdir()
            ark_cancel("extraction", ["--batch", "--destination", str(extracted), str(archive)])
            count = len(list(extracted.rglob("*.bin")))
            assert count < 100000, count
            time.sleep(.3)
            assert len(list(extracted.rglob("*.bin"))) == count
            cases[-1]["outputStopped"] = True
            assert len(list(archive_source.glob("*.bin"))) == 10000
            assert all(hashlib.sha256(p.read_bytes()).digest() == hashlib.sha256(block).digest()
                       for p in archive_source.iterdir())
            # The XZ backend may keep finishing its internal compression work.
            # The viewer mirrors KDE's result without imposing process control.
            ark_cancel("compression-xz-native-result",
                       ["--add-to", str(root / "cancelled.tar.xz"), archive_source.name], False)

        if not a.viewer:
            assert all(cpu[name] < 10 for name in ("paused-visible", "paused-hidden", "running-hidden", "idle-hidden")), cpu
        report = {"cpuPercentOfOneCore": cpu, "cases": cases,
                  "platform": os.environ["QT_QPA_PLATFORM"], "fixtures": "generated temporary files only"}
        a.report.write_text(json.dumps(report, indent=2) + "\n")
        print(json.dumps(report, indent=2), flush=True)
finally:
    for process in reversed(processes):
        if process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
    output.close()
