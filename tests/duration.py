#!/usr/bin/python3
"""Check active duration through actual KIO pause/resume and retained completion."""
import argparse
import hashlib
import http.server
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import time

import dbus

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('build', type=Path)
parser.add_argument('--output', type=Path)
parser.add_argument('--inner', action='store_true')
parser.add_argument('--live', action='store_true', help='Use an enabled, idle desktop viewer with automatic close disabled')
args = parser.parse_args()
build = args.build.resolve()
output = args.output.resolve() if args.output else None
if output:
    output.mkdir(parents=True, exist_ok=True)

if not args.inner and not args.live:
    with tempfile.TemporaryDirectory(prefix='winixcopy-duration-profile-') as temporary:
        env = os.environ.copy()
        for kind in ['CONFIG', 'DATA', 'CACHE', 'STATE', 'RUNTIME']:
            folder = Path(temporary)/kind.lower()
            folder.mkdir(mode=0o700)
            env['XDG_'+kind+('_DIR' if kind == 'RUNTIME' else '_HOME')] = str(folder)
        env.update(QT_QPA_PLATFORM='offscreen', QT_QUICK_BACKEND='software',
                   WINIXEXPLORER_DESKTOP_CONFIG_HOME=env['XDG_CONFIG_HOME'],
                   WINIXCOPY_LOG_DIRECTORY=str(Path(temporary)/'logs'),
                   WINIXCOPY_LOG_RECOVERY_DIRECTORY=str(Path(temporary)/'recovery'),
                   XDG_DATA_DIRS='/usr/local/share:/usr/share')
        command = ['dbus-run-session', '--', '/usr/bin/python3', __file__, str(build), '--inner']
        if output:
            command += ['--output', str(output)]
        raise SystemExit(subprocess.run(command, env=env, timeout=45).returncode)

bus = dbus.SessionBus()
processes = []
checks = []
samples = []


def check(condition, label):
    assert condition, label
    checks.append(label)
    print('PASS '+label, flush=True)


def api():
    return dbus.Interface(bus.get_object('org.winix.Copy', '/WinixCopy'), 'org.winix.Copy1')


def status():
    return json.loads(api().Status())


def wait(fn, timeout=10):
    deadline = time.monotonic()+timeout
    while time.monotonic() < deadline:
        try:
            result = fn()
            if result:
                return result
        except (dbus.DBusException, KeyError):
            pass
        time.sleep(.02)
    raise AssertionError('Native duration/state timed out')


def current():
    job = next(j for j in status()['jobs'] if j['token'] == token)
    samples.append({'at': time.monotonic(), 'state': job['state'],
                    'durationMs': job['presentation']['durationMs'],
                    'text': job['presentation']['durationText']})
    return job


def duration():
    return current()['presentation']['durationMs']


with tempfile.TemporaryDirectory(prefix='winixcopy-duration-native-') as temporary:
    root = Path(temporary)
    log = (output/'processes.log').open('w') if output else (root/'processes.log').open('w')

    def spawn(command):
        process = subprocess.Popen(command, stdout=log, stderr=log)
        processes.append(process)
        return process

    body = bytes(range(256))*32768

    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, *arguments):
            pass

        def do_GET(self):
            self.send_response(200)
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            try:
                for offset in range(0, len(body), 32768):
                    self.wfile.write(body[offset:offset+32768])
                    self.wfile.flush()
                    time.sleep(.04)
            except (BrokenPipeError, ConnectionResetError):
                pass

    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    token = None
    try:
        if not args.live:
            (Path(os.environ['XDG_CONFIG_HOME'])/'winixcopyrc').write_text(
                '[Integration]\nEnabled=true\n[Logs]\nEnabled=false\n[Window]\nAutoClose=false\n')
            qml = root/'Harness.qml'
            qml.write_text('import QtQuick\nimport "'+(build/'plasma').as_uri()+'" as C\n'
                           'QtObject {property QtObject forwarder: C.Forwarder {}; readonly property bool active: forwarder.active}')
            spawn([build/'winix-copy', '--background'])
            spawn([build/'winixcopy-bridge-host', qml])
            wait(lambda: bus.name_has_owner('org.winix.Copy') and bus.name_has_owner('org.winix.CopyTestBridge'))
            bridge = dbus.Interface(bus.get_object('org.winix.CopyTestBridge', '/Host'), 'org.winix.CopyTestBridge1')
            wait(lambda: json.loads(bridge.Status())['active'])
        initial = status()
        assert initial['enabled'] and not initial['jobs'] and not initial['autoClose'], initial
        destination = root/'Native duration.bin'
        started = time.monotonic()
        source = f'http://127.0.0.1:{server.server_port}/Native-duration.bin'
        copier = spawn(['kioclient', '--interactive', 'copy', source, destination.as_uri()])
        job = wait(lambda: next((j for j in status()['jobs'] if j['state'] == 'running'
                               and j.get('value1') == source and j.get('processedBytes', 0)>0), None))
        token = job['token']
        reference_started = time.monotonic()
        initial_duration = job['presentation']['durationMs']
        startup_delay_ms = (reference_started-started)*1000-initial_duration
        check(job['suspendable'], 'real native transfer advertises pause/resume')
        observed_pause_seconds = 0
        time.sleep(1.2)
        for cycle in range(3):
            before = duration()
            check(api().Control(token, 'pause'), f'pause {cycle+1} reaches native job')
            wait(lambda: current()['state'] == 'paused')
            paused_at = time.monotonic()
            frozen = duration()
            time.sleep(1.1)
            check(duration() == frozen, f'pause {cycle+1} excludes all suspended time exactly')
            check(api().Control(token, 'resume'), f'resume {cycle+1} reaches native job')
            wait(lambda: current()['state'] == 'running')
            observed_pause_seconds += time.monotonic()-paused_at
            time.sleep(.25)
            check(duration() >= frozen+240 and duration() >= before, f'resume {cycle+1} continues the same counter')
        api().Hide()
        hidden = duration()
        time.sleep(.5)
        check(duration() >= hidden+490 and not status()['visible'], 'hidden window continues active duration')
        api().Show()
        if output:
            check(api().SaveScreenshot(str(output/'running.png')), 'running native window captured')
        copier.wait(timeout=20)
        check(copier.returncode == 0 and destination.read_bytes() == body, 'native copy completes with identical contents')
        final = wait(lambda: (j if (j := current())['state'] == 'stopped' else None))
        ended_at = time.monotonic()
        ended = final['presentation']['durationMs']
        expected = initial_duration+(ended_at-reference_started-observed_pause_seconds)*1000
        check(abs(ended-expected)<250, 'active duration agrees with independent monotonic timing within reporting latency')
        time.sleep(3)
        check(duration() == ended and status()['visible'], 'retained completed operation freezes duration after normal close delay')
        check(not final['error'], 'native success confirmed')
        if output:
            check(api().SaveScreenshot(str(output/'finished.png')), 'retained native completion captured')
            (output/'results.json').write_text(json.dumps({
                'checks': checks, 'samples': samples, 'durationMs': ended,
                'referenceMs': expected, 'pauseSeconds': observed_pause_seconds,
                'unobservedStartupMs': startup_delay_ms,
                'sha256': hashlib.sha256(body).hexdigest(), 'live': args.live,
            }, indent=2)+'\n')
    finally:
        if args.live and token:
            # Never close unrelated operations that may have appeared during the test.
            jobs = status()['jobs']
            if jobs and all(j['token'] == token and j['state'] == 'stopped' for j in jobs):
                api().Close()
        for process in reversed(processes):
            if process.poll() is None:
                process.terminate()
                process.wait(timeout=5)
        server.shutdown()
        log.close()
