#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise an installed RPM, D-Bus activation, the full applet and native logs."""
import argparse
import hashlib
import http.server
import json
import os
from pathlib import Path
import signal
import shutil
import sqlite3
import subprocess
import sys
import threading
import tempfile
import time

import dbus
from x11_session import x11_environment

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('package', type=Path)
parser.add_argument('profile', type=Path)
parser.add_argument('--inner', action='store_true')
parser.add_argument('--driver', type=Path, help='Native KIO publisher fixture with an explicit desktop identity')
args = parser.parse_args()
root = args.profile.resolve()
root.mkdir(parents=True, exist_ok=True)

if not args.inner:
    runtime = tempfile.TemporaryDirectory(prefix='wc-x11-')
    environment = os.environ.copy()
    environment['XDG_RUNTIME_DIR'] = runtime.name
    (root / 'runtime-location.txt').write_text(runtime.name + '\n')
    for kind in ('CONFIG', 'DATA', 'CACHE', 'STATE'):
        path = root / kind.lower()
        path.mkdir(mode=0o700, exist_ok=True)
        environment['XDG_' + kind + ('_DIR' if kind == 'RUNTIME' else '_HOME')] = str(path)
    environment.update(QT_QUICK_BACKEND='software', QT_FORCE_STDERR_LOGGING='1',
                       QT_NO_XDG_DESKTOP_PORTAL='1', NO_AT_BRIDGE='1', QT_ACCESSIBILITY='0',
                       WINIXCOPY_LOG_DIRECTORY=str(root / 'logs'))
    with x11_environment(environment) as environment, (root / 'session.log').open('w') as log:
        result = subprocess.run(['dbus-run-session', '--', sys.executable, __file__,
                                 str(args.package.resolve()), str(root), '--inner',
                                 *(['--driver', str(args.driver.resolve())] if args.driver else [])],
                                env=environment, stdout=log, stderr=log, timeout=120)
    print((root / 'session.log').read_text()[-12000:])
    runtime.cleanup()
    raise SystemExit(result.returncode)


def wait(callback, timeout=20):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        try:
            value = callback()
            if value:
                return value
        except (dbus.DBusException, sqlite3.Error, FileNotFoundError):
            pass
        assert time.monotonic() < end
        time.sleep(.05)
    raise AssertionError('Timed out: ' + str(callback))


def command(arguments):
    result = subprocess.run(list(map(str, arguments)), capture_output=True, text=True, timeout=40)
    if result.returncode:
        raise RuntimeError(f'{arguments}: {result.stdout}\n{result.stderr}')
    return result


results = []
def passed(message):
    results.append(message)
    print('PASS ' + message, flush=True)


version = command(['rpm', '-qp', '--qf', '%{VERSION}-%{RELEASE}', args.package]).stdout.strip()
dependencies = command(['rpm', '-qp', '--requires', args.package]).stdout
assert not any(' = ' in line and line.startswith(('python(abi)', 'qt6-', 'kf6-')) for line in dependencies.splitlines()), dependencies
assert all(name in dependencies for name in ['python3-dbus', 'plasma-workspace', 'qt6-qtwayland',
                                             'kf6-kio-core-libs', 'kf6-kjobwidgets'])
assert not any(name in dependencies for name in ['gcc-c++', 'cmake(', '-devel', 'rpm-build'])
assert command(['rpm', '-q', '--qf', '%{VERSION}-%{RELEASE}', 'winix-copy']).stdout.strip() == version
assert not command(['rpm', '-V', 'winix-copy']).stdout.strip()
command(['sudo', 'dnf', 'check'])
passed('native package dependencies resolve without fixed-version equality requirements')

timer = Path('/usr/lib/systemd/user/winixcopy-capture.timer')
assert not timer.exists()
assert not Path('/usr/share/winixcopy/capture-sdk').exists()
assert subprocess.run(['sudo', 'test', '!', '-e', '/root/.config/winixcopyrc']).returncode == 0
passed('prebuilt package contains no compilation timer/source SDK and does not configure root')

bus = dbus.SessionBus()
viewer_pid = None
applet = None
copy = None
server = None
with (root / 'applications.log').open('w') as application_log:
    try:
        command(['/usr/bin/winix-copy', '--enable'])
        wait(lambda: bus.name_has_owner('org.winix.Copy'))
        api = dbus.Interface(bus.get_object('org.winix.Copy', '/WinixCopy'), 'org.winix.Copy1')
        viewer_pid = json.loads(api.Status())['pid']
        assert Path(f'/proc/{viewer_pid}/exe').resolve() == Path('/usr/bin/winix-copy')
        assert json.loads(api.Status())['enabled']
        passed('installed desktop action activates the packaged /usr/bin viewer over D-Bus')
        applet = subprocess.Popen(['plasmawindowed', 'org.kde.plasma.notifications'],
                                  stdout=application_log, stderr=application_log)
        wait(lambda: bus.name_has_owner('org.winix.CopyPlasmaBridge'), timeout=30)
        assert applet.poll() is None
        overlay = Path(os.environ['XDG_DATA_HOME']) / 'plasma/plasmoids/org.kde.plasma.notifications'
        assert json.loads((overlay / 'metadata.json').read_text())['KPlugin']['Id'] == 'org.kde.plasma.notifications'
        saved_applet = Path(os.environ['XDG_CONFIG_HOME']) / 'plasmawindowedrc'
        passed('complete native Plasma applet loads the packaged forwarding component')
        # Reopening the native applet exercises the persistent plugin identity,
        # including Plasma versions whose QML is embedded in the native plugin.
        applet.terminate()
        applet.wait(timeout=5)
        # KConfig writes on its own schedule; SIGTERM need not flush a new
        # profile. If a saved applet exists, its identity must remain native.
        if saved_applet.exists():
            assert 'plugin=org.kde.plasma.notifications' in saved_applet.read_text()
            assert 'org.winix.CopyNotifications' not in saved_applet.read_text()
        wait(lambda: not bus.name_has_owner('org.winix.CopyPlasmaBridge'))
        applet = subprocess.Popen(['plasmawindowed', 'org.kde.plasma.notifications'],
                                  stdout=application_log, stderr=application_log)
        wait(lambda: bus.name_has_owner('org.winix.CopyPlasmaBridge'), timeout=30)
        assert applet.poll() is None
        passed('native notification identity and integration survive an applet restart')

        # Keep a visible preference and native file records for upgrade/purge checks.
        command(['/usr/bin/winix-copy', '--configure-window', '{"autoClose":false}', '--background'])
        source = root / ('source-' + version)
        source.mkdir()
        for index in range(37):
            (source / f'{index:03d}_ملف.txt').write_text(str(index))
        destination = root / ('destination-' + version)
        before = set((root / 'logs').glob('*.sqlite'))
        command(['/usr/bin/winix-copy-run', 'kioclient', '--noninteractive', 'copy', source, destination])
        def copied():
            paths = set((root / 'logs').glob('*.sqlite')) - before
            for path in paths:
                with sqlite3.connect(path) as db:
                    if db.execute('SELECT complete,active,count,completed FROM meta').fetchone() == (1, 0, 38, 38):
                        assert db.execute('PRAGMA integrity_check').fetchone() == ('ok',)
                        assert db.execute("SELECT COUNT(*),COUNT(DISTINCT source) FROM items WHERE kind!='Directory'").fetchone() == (37, 37)
                        return path
        database = wait(copied)
        assert sorted(path.read_text() for path in destination.iterdir()) == sorted(str(i) for i in range(37))
        passed('installed native capture records all 37 Unicode files exactly once with a complete valid database')

        body = b'Winix Copy packaged HTTP transfer\n' * 131072
        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *unused):
                pass
            def do_HEAD(self):
                self.send_response(200)
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
            def do_GET(self):
                self.do_HEAD()
                try:
                    for offset in range(0, len(body), 32768):
                        self.wfile.write(body[offset:offset+32768])
                        self.wfile.flush()
                        time.sleep(.06)
                except (BrokenPipeError, ConnectionResetError):
                    pass
        server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        target = root / ('download-' + version)
        url = f'http://127.0.0.1:{server.server_port}/payload'
        # Recent kioclient no longer publishes progress without a desktop
        # identity. The fixture uses the native KIO API/tracker, as Dolphin does.
        publisher = ([str(args.driver.resolve()), 'copy', url, target.as_uri(), '--visible']
                     if args.driver else ['kioclient', '--interactive', 'copy', url, target.as_uri()])
        copy = subprocess.Popen(['/usr/bin/winix-copy-run', *publisher],
                                stdout=subprocess.PIPE if args.driver else application_log, stderr=application_log)
        def active():
            status = json.loads(api.Status())
            for job in status['jobs']:
                if job['state'] != 'running' or job.get('processedBytes', 0) <= 0 or not job.get('logPath'):
                    continue
                with sqlite3.connect(job['logPath']) as database:
                    plan = json.loads(database.execute('SELECT plan_json FROM meta').fetchone()[0])
                    if plan.get('engine') == 'KIO':
                        return job
        job = wait(active)
        assert job.get('logPath'), job
        assert json.loads(api.Status())['visible']
        api.SaveScreenshot(str(root / ('package-' + version + '.png')))
        stdout, _ = copy.communicate(timeout=25)
        assert copy.returncode == 0
        if args.driver:
            native_report = json.loads(stdout.decode().strip().splitlines()[-1])
            assert native_report['log'] == job['logPath'], (native_report, job)
            assert not native_report['logError'], native_report
        assert hashlib.sha256(target.read_bytes()).digest() == hashlib.sha256(body).digest()
        def finished():
            with sqlite3.connect(job['logPath']) as db:
                return db.execute('SELECT active,complete,count,completed FROM meta').fetchone() == (0, 1, 1, 1)
        wait(finished)
        passed('real HTTP copy opens the packaged progress window and binds the exact native file log')
        command(['/usr/bin/winix-copy', '--disable'])
        assert not json.loads(api.Status())['enabled']
        passed('disabling the installed viewer restores native presentation')
        (root / ('result-' + version + '.json')).write_text(json.dumps(
            {'version': version, 'passed': results, 'database': str(database)}, indent=2) + '\n')
    finally:
        if copy is not None and copy.poll() is None:
            copy.terminate()
            copy.wait(timeout=5)
        if server is not None:
            server.shutdown()
        if applet is not None and applet.poll() is None:
            applet.terminate()
            try:
                applet.wait(timeout=5)
            except subprocess.TimeoutExpired:
                applet.kill()
                applet.wait(timeout=5)
        if viewer_pid is not None:
            try:
                os.kill(viewer_pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
