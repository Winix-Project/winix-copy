#!/usr/bin/python3
"""Preserve exact KDE terminal results, including immediately removed jobs.

This publisher uses the real JobView protocol and Plasma notification model on
an isolated session bus. It never sends fixture snapshots directly to WinixCopy.
"""
import dbus
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import time

build = Path(sys.argv[1]).resolve()
qa = Path(sys.argv[2]).resolve()
qa.mkdir(parents=True, exist_ok=True)
if "--inner" not in sys.argv:
    with tempfile.TemporaryDirectory(prefix="winixcopy-native-results-") as temporary:
        env = os.environ.copy()
        for kind in ("CONFIG", "DATA", "STATE", "CACHE", "RUNTIME"):
            folder = Path(temporary) / kind.lower()
            folder.mkdir(mode=0o700)
            env["XDG_" + kind + ("_DIR" if kind == "RUNTIME" else "_HOME")] = str(folder)
        env.update(QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software",
                   QT_LOGGING_RULES="*.debug=false", XDG_DATA_DIRS="/usr/local/share:/usr/share",
                   XDG_CONFIG_DIRS="/etc/xdg")
        with (qa / "session.log").open("w") as output:
            result = subprocess.run(["dbus-run-session", "--", sys.executable,
                                     __file__, str(build), str(qa), "--inner"],
                                    env=env, stdout=output, stderr=output, timeout=70)
        print((qa / "session.log").read_text()[-6500:])
    raise SystemExit(result.returncode)

bus = dbus.SessionBus()
processes, results = [], []


def wait(fn, timeout=8):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        try:
            value = fn()
            if value:
                return value
        except (dbus.DBusException, KeyError):
            pass
        time.sleep(.01)
    raise AssertionError("Timed out waiting for native result")


with tempfile.TemporaryDirectory(prefix="winixcopy-result-files-") as temporary:
    root = Path(temporary)
    env = os.environ | {"WINIXCOPY_LOG_DIRECTORY": str(root / "logs")}
    (Path(env["XDG_CONFIG_HOME"]) / "winixcopyrc").write_text("[Integration]\nEnabled=true\n")
    qml = root / "Harness.qml"
    qml.write_text('import QtQuick\nimport "' + (build / "plasma").as_uri() +
                   '" as C\nQtObject {property QtObject forwarder: C.Forwarder {}; '
                   'readonly property bool active: forwarder.active; readonly property int count: forwarder.count}')
    with (qa / "processes.log").open("w") as output:
        try:
            for args in ([build / "winix-copy", "--background"], [build / "winixcopy-bridge-host", qml]):
                processes.append(subprocess.Popen(list(map(str, args)), env=env, stdout=output, stderr=output))
            wait(lambda: bus.name_has_owner("org.winix.Copy") and bus.name_has_owner("org.winix.CopyTestBridge"))
            api = dbus.Interface(bus.get_object("org.winix.Copy", "/WinixCopy"), "org.winix.Copy1")
            host = dbus.Interface(bus.get_object("org.winix.CopyTestBridge", "/Host"), "org.winix.CopyTestBridge1")
            wait(lambda: json.loads(host.Status())["active"])
            server = dbus.Interface(bus.get_object("org.kde.JobViewServer", "/JobViewServer"), "org.kde.JobViewServerV2")

            def jobs():
                return {j["token"]: j for j in json.loads(api.Status())["jobs"]}

            def publish(label, connection=None):
                connection = connection or bus
                source_server = dbus.Interface(connection.get_object("org.kde.JobViewServer", "/JobViewServer"), "org.kde.JobViewServerV2")
                path = source_server.requestView("org.kde.ark", dbus.Int32(3),
                                          dbus.Dictionary({"immediate": True, "title": label}, signature="sv"))
                view = dbus.Interface(connection.get_object("org.kde.JobViewServer", path), "org.kde.JobViewV3")
                view.update(dbus.Dictionary({"title": label, "percent": dbus.UInt32(25),
                                             "descriptionLabel1": "Source", "descriptionValue1": "/fixture/" + label}, signature="sv"))
                ident = str(path).rsplit("_", 1)[1]
                job = wait(lambda: next((j for token, j in jobs().items()
                                         if token.rsplit(":", 1)[1] == ident and j["summary"] == label), None))
                return view, job

            def saved(path):
                with sqlite3.connect(Path(path).as_uri() + "?mode=ro", uri=True) as db:
                    row = db.execute("SELECT state,detail,error FROM items").fetchone()
                    active = db.execute("SELECT active FROM meta").fetchone()[0]
                    return row if not active else None

            def end(view, code, message=""):
                view.terminate(dbus.UInt32(code), message, dbus.Dictionary({}, signature="sv"))

            cases = [
                (1, True, "Cancelled", "cancel-request-immediate-native-removal"),
                (0, True, "Completed", "completion-racing-cancel"),
                (5, True, "Failed", "failure-racing-cancel"),
                (1, False, "Cancelled", "cancellation-in-source-application"),
                (0, False, "Completed", "native-success"),
                (5, False, "Failed", "native-failure"),
            ]
            # Rapid geometry writes race bridge configuration snapshots. An
            # empty read previously disabled forwarding for a moment and lost
            # the native cancellation result, leaving an Unconfirmed log.
            cases.extend((1, False, "Cancelled", f"source-cancel-removal-race-{i}") for i in range(40))
            for code, requested, expected, name in cases:
                view, job = publish(name)
                if requested:
                    assert api.Control(job["token"], "cancel")
                end(view, code, "Native fixture failure" if code == 5 else "")
                row = wait(lambda: saved(job["logPath"]))
                assert row[0] == expected and row[2] == code, (name, row, expected)
                if code == 1 or requested and code == 0:
                    wait(lambda: job["token"] not in jobs())
                if code == 5:
                    current = wait(lambda: jobs().get(job["token"], {}).get("state") == "stopped")
                    assert current and jobs()[job["token"]]["body"] == "Native fixture failure"
                results.append({"case": name, "nativeError": code, "state": row[0], "detail": row[1]})
                print("PASS", name, row[0], flush=True)
                api.Close()

            first, a = publish("concurrent-a")
            second, b = publish("concurrent-b")
            assert api.Control(a["token"], "cancel")
            end(first, 1)
            assert wait(lambda: saved(a["logPath"]))[0] == "Cancelled"
            assert jobs()[b["token"]]["state"] == "running"
            end(second, 0)
            assert wait(lambda: saved(b["logPath"]))[0] == "Completed"
            results.append({"case": "concurrent-identities", "states": ["Cancelled", "Completed"]})
            api.Close()

            view, job = publish("native-cancel-timeout")
            assert api.Control(job["token"], "cancel")
            # Deliberately do not acknowledge: KDE itself reports cancellation
            # after its normal two-second timeout. WinixCopy must mirror that result.
            row = wait(lambda: saved(job["logPath"]))
            assert row[0] == "Cancelled" and row[2] == 1, row
            wait(lambda: job["token"] not in jobs())
            results.append({"case": "KDE-cancel-timeout", "state": row[0], "nativeError": row[2]})

            source = dbus.bus.BusConnection(os.environ["DBUS_SESSION_BUS_ADDRESS"])
            view, job = publish("source-connection-loss", source)
            source.close()
            row = wait(lambda: saved(job["logPath"]))
            assert row[0] == "Failed" and row[2] not in (0, 1), row
            reported = wait(lambda: jobs().get(job["token"], {}).get("state") == "stopped")
            assert reported and jobs()[job["token"]]["error"] == row[2]
            results.append({"case": "source-connection-loss", "state": row[0], "nativeError": row[2]})
            api.Close()
            (qa / "results.json").write_text(json.dumps({"passed": len(results), "cases": results}, indent=2) + "\n")
        finally:
            for process in reversed(processes):
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=4)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()
