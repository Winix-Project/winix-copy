#!/usr/bin/python3
"""Window preferences and native JobView completion on a private session bus."""
import dbus
import dbus.service
import http.server
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time

build = Path(sys.argv[1]).resolve()
if '--inner' not in sys.argv:
    with tempfile.TemporaryDirectory(prefix='winixcopy-auto-close-') as temporary:
        env = os.environ.copy()
        for kind in ['CONFIG', 'DATA', 'CACHE', 'STATE', 'RUNTIME']:
            folder = Path(temporary)/kind.lower(); folder.mkdir(mode=0o700)
            env['XDG_'+kind+('_DIR' if kind == 'RUNTIME' else '_HOME')] = str(folder)
        env.update(QT_QPA_PLATFORM='offscreen', QT_QUICK_BACKEND='software',
                   WINIXEXPLORER_DESKTOP_CONFIG_HOME=env['XDG_CONFIG_HOME'],
                   WINIXCOPY_LOG_DIRECTORY=str(Path(temporary)/'logs'), XDG_DATA_DIRS='/usr/local/share:/usr/share')
        raise SystemExit(subprocess.run(['dbus-run-session', '--', sys.executable, __file__, str(build), '--inner'], env=env, timeout=60).returncode)

bus = dbus.SessionBus()
processes = []
def wait(fn, timeout=8):
    until = time.monotonic()+timeout
    while time.monotonic()<until:
        try:
            result = fn()
            if result: return result
        except (dbus.DBusException, KeyError): pass
        time.sleep(.025)
    raise AssertionError('Native completion timed out')
def check(value, label):
    assert value, label
    print('PASS '+label, flush=True)
def cli(value):
    return subprocess.run([build/'winix-copy', '--configure-window', json.dumps(value), '--background'], capture_output=True, timeout=10)
def api(): return dbus.Interface(bus.get_object('org.winix.Copy', '/WinixCopy'), 'org.winix.Copy1')
def status(): return json.loads(api().Status())
def jobs(): return {j['token']: j for j in status()['jobs']}

config = Path(os.environ['XDG_CONFIG_HOME'])/'winixcopyrc'
config.write_text('[Integration]\nEnabled=true\n[Logs]\nEnabled=false\n')
check(cli({'autoClose': False}).returncode == 0 and not bus.name_has_owner('org.winix.Copy'), 'save while stopped without starting a persistent viewer')
check(cli({'windowsStyleTitleBar': False}).returncode == 0, 'save native title bar independently')
check('WindowsStyleTitleBar=false' in config.read_text() and 'AutoClose=false' in config.read_text(), 'title-bar-only request preserves auto-close')
check(cli({'autoClose': True}).returncode == 0 and 'WindowsStyleTitleBar=false' in config.read_text(), 'old window client preserves title bar')
check(cli({'autoClose': False, 'windowsStyleTitleBar': True}).returncode == 0, 'save both window choices')
before = config.read_bytes()
for invalid in [None, [], {}, {'autoClose': None}, {'autoClose': 'false'}, {'autoClose': 0}, {'windowsStyleTitleBar': 'false'}, {'windowsStyleTitleBar': None}, {'unknown': True}, {'autoClose': True, 'unknown': False}]:
    check(cli(invalid).returncode != 0 and config.read_bytes() == before, 'invalid preference leaves settings intact '+str(invalid))

with tempfile.TemporaryDirectory(prefix='winixcopy-auto-close-native-') as temporary:
    qml = Path(temporary)/'Harness.qml'
    qml.write_text('import QtQuick\nimport "'+(build/'plasma').as_uri()+'" as C\nQtObject {property QtObject forwarder: C.Forwarder {}; readonly property bool active: forwarder.active}')
    with (Path(temporary)/'processes.log').open('w') as output:
        try:
            for args in [[build/'winix-copy', '--background'], [build/'winixcopy-bridge-host', qml]]:
                processes.append(subprocess.Popen(args, stdout=output, stderr=output))
            wait(lambda: bus.name_has_owner('org.winix.Copy') and bus.name_has_owner('org.winix.CopyTestBridge'))
            bridge = dbus.Interface(bus.get_object('org.winix.CopyTestBridge', '/Host'), 'org.winix.CopyTestBridge1')
            wait(lambda: json.loads(bridge.Status())['active'])
            check(not status()['autoClose'], 'disabled preference survives restart')
            def publish(label):
                server = dbus.Interface(bus.get_object('org.kde.JobViewServer', '/JobViewServer'), 'org.kde.JobViewServerV2')
                path = server.requestView('org.kde.ark', dbus.Int32(3), dbus.Dictionary({'immediate': True, 'title': label}, signature='sv'))
                view = dbus.Interface(bus.get_object('org.kde.JobViewServer', path), 'org.kde.JobViewV3')
                view.update(dbus.Dictionary({'title': label, 'percent': dbus.UInt32(30)}, signature='sv'))
                ident = str(path).rsplit('_', 1)[1]
                job = wait(lambda: next((j for token, j in jobs().items() if token.rsplit(':', 1)[1] == ident), None))
                return view, job['token']
            def end(view, code=0):
                view.terminate(dbus.UInt32(code), 'Native error' if code == 5 else '', dbus.Dictionary({}, signature='sv'))
            first, a = publish('Retained success'); end(first)
            wait(lambda: jobs().get(a, {}).get('state') == 'stopped')
            time.sleep(2.9)
            check(a in jobs() and status()['visible'] and jobs()[a]['presentation']['percentage'] == 100, 'success remains visible after automatic-close delay')
            second, b = publish('Concurrent operation')
            check(a in jobs() and jobs()[b]['state'] == 'running', 'new operation retains completed card')
            end(second, 5); wait(lambda: jobs().get(b, {}).get('error') == 5)
            check(a in jobs(), 'native failure does not discard retained success')
            api().Close(); check(not jobs() and not status()['visible'], 'manual close dismisses finished cards')
            check(cli({'autoClose': True}).returncode == 0 and status()['autoClose'], 'enable in running viewer')
            third, c = publish('Disable pending close'); end(third)
            wait(lambda: jobs().get(c, {}).get('state') == 'stopped')
            check(cli({'autoClose': False}).returncode == 0, 'disable during pending close')
            time.sleep(2.9); check(c in jobs() and status()['visible'], 'pending timeout respects disabled preference')
            check(cli({'autoClose': True}).returncode == 0, 'enable with retained success')
            wait(lambda: c not in jobs()); check(not status()['visible'], 'enabling dismisses retained success after normal delay')
            fourth, d = publish('Automatic close'); end(fourth)
            wait(lambda: d not in jobs()); check(not status()['visible'], 'enabled preference closes native success')
            check(cli({'autoClose': False}).returncode == 0, 'disable before cancellation')
            cancelled, e = publish('Native cancellation'); end(cancelled, 1)
            wait(lambda: e not in jobs()); check(not status()['visible'], 'native cancellation keeps existing dismissal behavior')
            payload = b'WinixCopy automatic-close real KIO fixture\n'*8192
            class Handler(http.server.BaseHTTPRequestHandler):
                def log_message(self, *args): pass
                def do_GET(self):
                    self.send_response(200); self.send_header('Content-Length', str(len(payload))); self.end_headers()
                    for offset in range(0, len(payload), 4096):
                        self.wfile.write(payload[offset:offset+4096]); self.wfile.flush(); time.sleep(.025)
            with http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler) as server:
                threading.Thread(target=server.serve_forever, daemon=True).start()
                target = Path(temporary)/'native copied file.txt'
                transfer = subprocess.Popen(['kioclient', '--interactive', 'copy', f'http://127.0.0.1:{server.server_port}/file', target.as_uri()], stdout=output, stderr=output)
                processes.append(transfer)
                job = wait(lambda: next(iter(jobs().values()), None))
                check(transfer.wait(timeout=10) == 0 and target.read_bytes() == payload, 'real KIO transfer completes with matching contents')
                token = job['token']; wait(lambda: jobs().get(token, {}).get('state') == 'stopped')
                time.sleep(2.9)
                check(token in jobs() and status()['visible'] and jobs()[token]['presentation']['percentage'] == 100, 'real copied operation remains at completed progress')
                api().Close(); server.shutdown()
            # Exercise the existing 128-card bound without creating 129 native
            # jobs. This private-bus publisher owns the trusted bridge identity.
            processes[1].terminate(); processes[1].wait(timeout=4)
            wait(lambda: not bus.name_has_owner('org.winix.CopyPlasmaBridge'))
            trusted = dbus.service.BusName('org.winix.CopyPlasmaBridge', bus)
            for number in range(129):
                check(api().Update('capacity:'+str(number), json.dumps(dict(summary='Completed fixture', state='stopped', error=0, percentage=100))), 'retained card '+str(number))
            check(len(jobs()) == 128, 'finished cards obey the existing presentation bound')
            check(api().Update('capacity:live', json.dumps(dict(summary='New live operation', state='running', error=0, percentage=1, killable=True))), 'new live operation accepted at retained-card bound')
            check(len(jobs()) == 128 and jobs()['capacity:live']['state'] == 'running', 'retained results never hide a new operation at capacity')
        finally:
            for process in reversed(processes):
                if process.poll() is None:
                    process.terminate()
                    try: process.wait(timeout=4)
                    except subprocess.TimeoutExpired: process.kill(); process.wait()
