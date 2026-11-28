#!/usr/bin/python3
"""Recover the actual Plasma forwarder repeatedly, then verify one native KIO copy."""
import argparse
import dbus
import hashlib
import http.server
import json
import os
from pathlib import Path
import signal
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('build', type=Path)
parser.add_argument('qa', type=Path)
parser.add_argument('--capture-directory', type=Path)
parser.add_argument('--binding-directory', type=Path)
parser.add_argument('--inner', action='store_true')
args = parser.parse_args()
build, qa = args.build.resolve(), args.qa.resolve()
qa.mkdir(parents=True, exist_ok=True)
if not args.inner:
    with tempfile.TemporaryDirectory(prefix='winixcopy-presentation-recovery-') as temporary:
        env = os.environ.copy()
        for key in list(env):
            if key.startswith(('WINIXEXPLORER_DESKTOP_', 'WINIXCOPY_')):
                env.pop(key)
        for kind in ('CONFIG', 'DATA', 'CACHE', 'STATE', 'RUNTIME'):
            path = Path(temporary)/kind.lower()
            path.mkdir(mode=0o700)
            env['XDG_'+kind+('_DIR' if kind == 'RUNTIME' else '_HOME')] = str(path)
        env.update(QT_QPA_PLATFORM='offscreen', QT_QUICK_BACKEND='software',
                   QT_NO_XDG_DESKTOP_PORTAL='1', QT_LOGGING_RULES='*.debug=false',
                   XDG_CONFIG_DIRS=str(Path(temporary)/'config'),
                   XDG_DATA_DIRS='/usr/local/share:/usr/share',
                   WINIXCOPY_LOG_WRITER=str(build/'winix-copy-log-writer'))
        with (qa/'session.log').open('w') as log:
            result = subprocess.run(['dbus-run-session', '--', sys.executable, __file__,
                                     *sys.argv[1:], '--inner'], env=env,
                                    stdout=log, stderr=log, timeout=90)
        output = (qa/'session.log').read_text()
        print('\n'.join(x for x in output.splitlines() if x.startswith('PASS '))
              if result.returncode == 0 else output[-6000:])
        raise SystemExit(result.returncode)

bus = dbus.SessionBus()
processes, results = [], []
root = Path(os.environ['XDG_CONFIG_HOME']).parent
(root/'config/winixcopyrc').write_text('[Integration]\nEnabled=true\n[Logs]\nEnabled=false\n')
qml = root/'Harness.qml'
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
 readonly property string report: JSON.stringify({liveJobs: forwarder.bridge.liveJobs,
   nativeVisible: nativeModel.showJobs, nativeRows: nativeModel.rowCount()})
 function rejectUpdate() { forwarder.bridge.publish("rejected-fixture", {state:"invalid"}); }
}''')


def wait(fn, timeout=8):
    end = time.monotonic()+timeout
    while time.monotonic() < end:
        try:
            value = fn()
            if value:
                return value
        except (dbus.DBusException, KeyError, sqlite3.OperationalError):
            pass
        time.sleep(.02)
    raise AssertionError('Presentation recovery condition timed out')


def check(condition, name):
    assert condition, name
    results.append(name)
    print('PASS '+name, flush=True)


def spawn(command, env=None):
    p = subprocess.Popen(list(map(str, command)), env=env, stdout=output, stderr=output)
    processes.append(p)
    return p


with (qa/'processes.log').open('w') as output:
    server = None
    viewer = None
    try:
        viewer = spawn([build/'winix-copy', '--background'])
        spawn([build/'winixcopy-bridge-host', qml])
        wait(lambda: bus.name_has_owner('org.winix.Copy') and bus.name_has_owner('org.winix.CopyTestBridge'))
        api = dbus.Interface(bus.get_object('org.winix.Copy', '/WinixCopy'), 'org.winix.Copy1')
        host = dbus.Interface(bus.get_object('org.winix.CopyTestBridge', '/Host'), 'org.winix.CopyTestBridge1')

        def status():
            return json.loads(api.Status())

        def active():
            return json.loads(host.Status())['active']

        def jobs():
            return {j['token']: j for j in status()['jobs']}

        def job_ids():
            return {token.rsplit(':', 1)[1] for token in jobs()}

        def native_visible():
            return json.loads(host.Inspect())['nativeVisible']

        def recovered(expected):
            return active() and not status()['nativeFallback'] and job_ids() == expected

        wait(active)
        native = dbus.Interface(bus.get_object('org.kde.JobViewServer', '/JobViewServer'), 'org.kde.JobViewServerV2')

        def publish(title):
            path = native.requestView('org.kde.ark', dbus.Int32(3),
                                      dbus.Dictionary({'immediate': True, 'title': title}, signature='sv'))
            view = dbus.Interface(bus.get_object('org.kde.JobViewServer', path), 'org.kde.JobViewV3')
            view.update(dbus.Dictionary({'percent': dbus.UInt32(25)}, signature='sv'))
            return view, str(path).rsplit('_', 1)[1]

        def end(view):
            view.terminate(dbus.UInt32(1), '', dbus.Dictionary({}, signature='sv'))

        a, ident_a = publish('recovery-running')
        b, ident_b = publish('recovery-paused')
        expected = {ident_a, ident_b}
        wait(lambda: job_ids() == expected)
        paused = dbus.Interface(bus.get_object('org.kde.JobViewServer', '/org/kde/notificationmanager/jobs/JobView_'+ident_b),
                                'org.kde.JobViewV2')
        paused.setSuspended(True)
        wait(lambda: any(j['state'] == 'paused' for j in jobs().values()))
        original_tokens = set(jobs())
        for cycle in range(3):
            prior=next(j for t,j in jobs().items() if t.rsplit(':',1)[1]==ident_a)['presentation']
            assert host.RejectUpdate()
            wait(lambda: status()['nativeFallback'] and not active() and not status()['visible'])
            assert native_visible()
            held=next(j for t,j in jobs().items() if t.rsplit(':',1)[1]==ident_a)['presentation']
            assert held['reportingSuspended'] and held['durationMs']>=prior['durationMs']
            if cycle == 0:
                end(b)
                c, ident_c = publish('started-during-outage')
                expected = {ident_a, ident_c}
                paused = dbus.Interface(bus.get_object('org.kde.JobViewServer', '/org/kde/notificationmanager/jobs/JobView_'+ident_c), 'org.kde.JobViewV2')
                paused.setSuspended(True)
            wait(lambda: recovered(expected), timeout=6)
            resumed=next(j for t,j in jobs().items() if t.rsplit(':',1)[1]==ident_a)['presentation']
            assert not resumed['reportingSuspended'] and resumed['durationMs']>=held['durationMs']
            check(any(j['state'] == 'paused' for j in jobs().values()) and
                  next(t for t in jobs() if t.rsplit(':', 1)[1] == ident_a) in original_tokens,
                  f'rejected update cycle {cycle+1}: same running/paused operations recover automatically')
        assert host.RejectUpdate()
        wait(lambda: status()['nativeFallback'] and not active())
        assert api.SetEnabled(False)
        time.sleep(2)
        check(not active() and not status()['enabled'] and native_visible(),
              'explicit disabling cancels automatic recovery')
        assert api.SetEnabled(True)
        wait(lambda: recovered(expected))
        end(a)
        end(c)
        wait(lambda: not jobs())

        # Terminal facts arriving during native presentation must finish the
        # retained card, without showing stale UI or losing successful/error history.
        assert api.ConfigureWindow(json.dumps({'autoClose': False}))
        for code in (0, 5):
            view, ident = publish('ends-during-outage-'+str(code))
            wait(lambda: ident in job_ids())
            assert host.RejectUpdate()
            wait(lambda: status()['nativeFallback'] and not active())
            view.terminate(dbus.UInt32(code), 'Native failure during outage' if code else '', dbus.Dictionary({}, signature='sv'))
            ended=wait(lambda: next((j for token,j in jobs().items()
                if token.rsplit(':',1)[1]==ident and j['state']=='stopped'),None))
            check(ended['error']==code and not status()['visible'],
                  f'native result {code} during outage finishes the retained card without reopening the window')
            wait(lambda: active() and not status()['nativeFallback'])
            assert ident in job_ids()
            api.Close();wait(lambda:not jobs())

        # Record an exact native source-side log when the optional adapter is available.
        source_capture = bool(args.capture_directory and args.binding_directory)
        if source_capture:
            assert api.ConfigureLogs(json.dumps({'enabled': True, 'directory': str(root/'logs'),
                                                  'autoDelete': False, 'retentionValue': 14,
                                                  'retentionUnit': 'days'}))
        body = (b'Winix Copy presentation recovery\n'*4096)*96
        requests = []

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def do_GET(self):
                requests.append(self.path)
                self.send_response(200)
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                try:
                    for offset in range(0, len(body), 16384):
                        self.wfile.write(body[offset:offset+16384])
                        self.wfile.flush()
                        time.sleep(.025)
                except (BrokenPipeError, ConnectionResetError):
                    pass

        server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        server.daemon_threads = True
        threading.Thread(target=server.serve_forever, daemon=True).start()
        destination = root/'native-copy.bin'
        env = os.environ.copy()
        if source_capture:
            env['LD_LIBRARY_PATH'] = ':'.join(map(str, (args.capture_directory, args.binding_directory)))
            env['WINIXCOPY_LOG_DIRECTORY'] = str(root/'logs')
        copy = spawn(['kioclient', '--interactive', 'copy', f'http://127.0.0.1:{server.server_port}/payload', destination.as_uri()], env)
        wait(lambda: len(jobs()) == 1 and next(iter(jobs().values())).get('processedBytes', 0) > 0)
        token, initial = next(iter(jobs().items()))
        log_path = initial.get('logPath', '')
        if source_capture:
            def item_log():
                with sqlite3.connect(Path(log_path).as_uri()+'?mode=ro', uri=True) as con:
                    return con.execute('SELECT scope FROM meta').fetchone()[0] == 'items'
            wait(item_log)
        wait(lambda: jobs()[token]['presentation']['historySamples']>=3 and jobs()[token]['presentation']['durationMs']>=1200)
        for cycle in range(2):
            original=jobs()[token]
            before = original['processedBytes']
            prior=original['presentation']
            os.kill(viewer.pid, signal.SIGSTOP)
            try:
                wait(lambda: not active())
                assert native_visible() and copy.poll() is None
                time.sleep(.35)
            finally:
                os.kill(viewer.pid, signal.SIGCONT)
            wait(lambda: active() and token in jobs() and not status()['nativeFallback'], timeout=7)
            resumed=jobs()[token]['presentation']
            check(resumed['durationMs']>=prior['durationMs'] and
                  resumed['historyStartFraction']==prior['historyStartFraction'] and
                  resumed['historyStartSpeed']==prior['historyStartSpeed'] and
                  resumed['historySamples']>=prior['historySamples']-4 and resumed['scale']>=prior['scale'],
                  f'unresponsive viewer cycle {cycle+1}: duration, previous graph samples and scale survive')
            check(jobs()[token]['processedBytes'] > before and copy.poll() is None and
                  (not source_capture or jobs()[token].get('logPath') == log_path),
                  f'unresponsive viewer cycle {cycle+1}: same KIO operation and exact log recover automatically')
        assert api.Control(token, 'pause')
        wait(lambda: jobs()[token]['state'] == 'paused')
        assert api.Control(token, 'resume')
        wait(lambda: jobs()[token]['state'] == 'running')
        check(True, 'pause/resume still control the original native operation after recovery')
        assert copy.wait(timeout=35) == 0
        check(requests == ['/payload'] and hashlib.sha256(destination.read_bytes()).digest() == hashlib.sha256(body).digest(),
              'native copy completes with matching SHA-256 and exactly one source request')
        if source_capture:
            def final_log():
                with sqlite3.connect(Path(log_path).as_uri()+'?mode=ro', uri=True) as con:
                    row = con.execute('SELECT active,complete,result_count FROM meta').fetchone()
                    return row == (0, 1, 1)
            wait(final_log)
            check(True, 'source-side file log retains one confirmed result across both outages')
        (qa/'results.json').write_text(json.dumps({'passed': len(results), 'checks': results,
                                                  'sourceCapture': source_capture,
                                                  'sha256': hashlib.sha256(body).hexdigest()}, indent=2)+'\n')
    except Exception:
        if bus.name_has_owner('org.winix.Copy'):
            print('Viewer state:', api.Status(), flush=True)
        output.flush()
        print((qa/'processes.log').read_text()[-5000:], flush=True)
        raise
    finally:
        if viewer is not None and viewer.poll() is None:
            os.kill(viewer.pid, signal.SIGCONT)
        for process in reversed(processes):
            if process.poll() is None:
                process.terminate()
            try:
                process.wait(timeout=4)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
        if server is not None:
            server.shutdown()
