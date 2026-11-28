#!/usr/bin/python3
"""Cancellation lifecycle, missing terminal snapshots and concurrent job isolation."""
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import time

import dbus


if "--inner" not in sys.argv:
    with tempfile.TemporaryDirectory(prefix="winixcopy-cancellation-") as temporary:
        env = os.environ.copy()
        for kind in ["CONFIG", "DATA", "CACHE", "STATE", "RUNTIME"]:
            path = Path(temporary) / kind.lower()
            path.mkdir(mode=0o700)
            env["XDG_" + kind + ("_DIR" if kind == "RUNTIME" else "_HOME")] = str(path)
        env.update(QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software")
        env.pop("WINIXCOPY_LOG_DIRECTORY", None)
        result = subprocess.run(
            ["dbus-run-session", "--", sys.executable, __file__, sys.argv[1], "--inner"],
            env=env, timeout=35)
    raise SystemExit(result.returncode)


def wait_for(predicate):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        if predicate():
            return
        time.sleep(.05)
    raise AssertionError("Timed out waiting for viewer")


def check(condition, description):
    assert condition, description
    print("PASS " + description, flush=True)


def snapshot(state="running", error=0, killable=True):
    return dict(summary="Copying cancellation fixture", state=state, error=error,
                body="Permission denied" if error == 5 else "", percentage=25,
                processedBytes=256, totalBytes=1024, killable=killable, suspendable=True)


def log_row(path):
    with sqlite3.connect(Path(path).as_uri() + "?mode=ro", uri=True) as connection:
        return connection.execute("SELECT state,detail FROM items").fetchone()


config = Path(os.environ["XDG_CONFIG_HOME"]) / "winixcopyrc"
config.write_text("[Integration]\nEnabled=true\n")
session = dbus.SessionBus()
session.request_name("org.winix.CopyPlasmaBridge", dbus.bus.NAME_FLAG_DO_NOT_QUEUE)
viewer = subprocess.Popen([str(Path(sys.argv[1]).resolve() / "winix-copy"), "--background"])
try:
    wait_for(lambda: session.name_has_owner("org.winix.Copy"))
    api = dbus.Interface(session.get_object("org.winix.Copy", "/WinixCopy"), "org.winix.Copy1")

    def status():
        return json.loads(api.Status())

    def update(token, **kwargs):
        assert api.Update(token, json.dumps(snapshot(**kwargs)))

    def jobs():
        return {job["token"]: job for job in status()["jobs"]}

    update("fixture:1")
    path = jobs()["fixture:1"]["logPath"]
    check(bool(api.Control("fixture:1", "cancel")), "a running job accepts cancellation")
    check(jobs()["fixture:1"]["state"] == "running" and status()["visible"],
          "the card remains until a terminal report or native model removal")
    check(not api.Control("fixture:1", "cancel"), "a duplicate request sends no second cancellation")
    api.Remove("fixture:1")
    check(not jobs() and not status()["visible"], "removal after cancellation clears the final card and hides the window")
    state, detail = log_row(path)
    check(state == "Unconfirmed" and "Cancellation was requested by the user" in detail,
          "a missing native result retains the request without inventing confirmed cancellation")
    update("fixture:1")
    update("fixture:1", state="stopped", error=1)
    check(not jobs() and not status()["visible"], "late progress and terminal snapshots never reopen a cancelled card")

    update("fixture:2")
    path = jobs()["fixture:2"]["logPath"]
    assert api.Control("fixture:2", "cancel")
    update("fixture:2", state="stopped", error=1)
    check(not jobs() and not status()["visible"], "a confirmed cancellation disappears without a stopped error card")
    state, detail = log_row(path)
    check(state == "Cancelled" and "Cancelled by the user." in detail,
          "a native cancelled result is retained with a neutral user-cancellation reason")
    api.Remove("fixture:2")

    update("fixture:3")
    update("fixture:4", state="paused")
    survivor = jobs()["fixture:4"]
    assert api.Control("fixture:3", "cancel")
    api.Remove("fixture:3")
    check(jobs() == {"fixture:4": survivor} and status()["visible"],
          "cancelling one operation leaves the other token, state, progress and log intact")
    assert api.Control("fixture:4", "cancel")
    update("fixture:4", state="stopped", error=1)
    check(not jobs() and not status()["visible"], "the final paused operation can also be cancelled and closed")

    update("fixture:5")
    assert api.Control("fixture:5", "cancel")
    update("fixture:5", state="stopped", error=5)
    api.Remove("fixture:5")
    check(jobs()["fixture:5"]["error"] == 5 and status()["visible"],
          "an actual failure racing cancellation remains visible with its native error")
    check(not api.Control("fixture:5", "cancel"), "a stopped operation cannot receive a native control command")

    update("fixture:6")
    api.Remove("fixture:6")
    check(jobs()["fixture:6"]["error"] == -1,
          "loss of reporting without user cancellation still warns about the unknown result")
    update("fixture:7", killable=False)
    check(not api.Control("fixture:7", "cancel") and "fixture:7" in jobs(),
          "an unsupported cancellation does not remove the operation")

    assert api.SetEnabled(False)
    assert api.SetEnabled(True)
    update("fixture:2")
    check("fixture:2" in jobs(), "integration reset clears old cancellation identities")
    path = jobs()["fixture:2"]["logPath"]
    assert api.Control("fixture:2", "cancel")
    update("fixture:2", state="stopped")
    check(not jobs() and not status()["visible"] and log_row(path)[0] == "Completed",
          "completion racing cancellation closes quietly while preserving actual native success")

    update("close:1")
    update("close:2", state="paused")
    paths = [job["logPath"] for job in jobs().values()]
    api.Hide()
    check(not status()["visible"] and len(jobs()) == 2,
          "explicit hiding preserves native operations")
    api.Show()
    api.Close()
    check(status()["visible"] and len(jobs()) == 2,
          "window close waits for both running and paused native operations to stop")
    check(all(not api.Control(token, "cancel") for token in jobs()),
          "window close already requested cancellation for every active token")
    update("close:1", state="stopped", error=1)
    update("close:2", state="stopped", error=1)
    check(not jobs() and not status()["visible"] and all(log_row(p)[0] == "Cancelled" for p in paths),
          "confirmed close cancellations remove all cards and preserve cancelled logs")
    update("close:1")
    check(not jobs(), "late progress cannot reopen an operation cancelled by window close")

    update("close:unsupported", killable=False)
    api.Close()
    check(status()["visible"] and "close:unsupported" in jobs(),
          "unsupported cancellation remains visible instead of claiming the operation stopped")
finally:
    viewer.terminate()
    viewer.wait(timeout=5)
