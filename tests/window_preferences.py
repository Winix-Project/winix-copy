#!/usr/bin/python3
"""Real process, legacy-service and KIO coverage for title-bar preferences."""
import configparser
import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib
import hashlib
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

build = Path(sys.argv[1]).resolve()
viewer_program = Path(os.environ.get('WINIXCOPY_TEST_PROGRAM', build / 'winix-copy'))
if '--inner' not in sys.argv and '--legacy' not in sys.argv:
    with tempfile.TemporaryDirectory(prefix='winixcopy-window-preferences-') as temporary:
        env = os.environ.copy()
        env['WINIX_TEST_DESKTOP_BUS'] = env.get('DBUS_SESSION_BUS_ADDRESS', '')
        for key in list(env):
            if key.startswith('WINIXEXPLORER_DESKTOP_'):
                env.pop(key)
        for name in ('config', 'data', 'cache', 'state'):
            folder = Path(temporary) / name
            folder.mkdir()
            env['XDG_' + name.upper() + '_HOME'] = str(folder)
        env.update(QT_QPA_PLATFORM=env.get('WINIXCOPY_TEST_PLATFORM', 'offscreen'),
                   QT_QUICK_BACKEND='software', QT_ACCESSIBILITY='0', NO_AT_BRIDGE='1',
                   QT_NO_XDG_DESKTOP_PORTAL='1', WINIX_COLOR_CONFIG=str(Path(temporary) / 'appearance'),
                   WINIXCOPY_LOG_DIRECTORY=str(Path(temporary) / 'logs'))
        process = subprocess.Popen(['dbus-run-session', '--', sys.executable, __file__, str(build), '--inner'],
                                   env=env, start_new_session=True)
        try:
            raise SystemExit(process.wait(timeout=70))
        finally:
            try:
                os.killpg(process.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass

DBusGMainLoop(set_as_default=True)
bus = dbus.SessionBus()
if '--legacy' in sys.argv:
    class Legacy(dbus.service.Object):
        @dbus.service.method('org.winix.Copy1', in_signature='s', out_signature='b')
        def ConfigureWindow(self, value):
            Path(os.environ['XDG_CONFIG_HOME'], 'legacy-called').write_text(value)
            return True
    name = dbus.service.BusName('org.winix.Copy', bus)
    legacy = Legacy(bus, '/WinixCopy')
    GLib.MainLoop().run()
    raise SystemExit()

report = {'samples': []}
config = Path(os.environ['XDG_CONFIG_HOME']) / 'winixcopyrc'
config.write_text('[Integration]\nEnabled=true\n[Window]\nWindowsStyleTitleBar=false\nAutoClose=false\n[Logs]\nEnabled=false\n')
processes = []

def wait(fn, timeout=6):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        try:
            value = fn()
            if value:
                return value
        except (dbus.DBusException, KeyError):
            pass
        time.sleep(.02)
    raise AssertionError('Window preferences test timed out')

def api():
    return dbus.Interface(bus.get_object('org.winix.Copy', '/WinixCopy'), 'org.winix.Copy1')

def status():
    return json.loads(api().Status())

def cli(value):
    start = time.monotonic()
    result = subprocess.run([viewer_program, '--configure-window', json.dumps(value), '--background'],
                            capture_output=True, timeout=5)
    report['samples'].append({'configure': value, 'seconds': time.monotonic() - start, 'exit': result.returncode})
    return result

def stop(process):
    process.terminate()
    process.wait(timeout=4)
    wait(lambda: not bus.name_has_owner('org.winix.Copy'))

def check_style(custom):
    value = status()
    assert value['windowPreferencesVersion'] == 2, value
    assert value['windowsStyleTitleBar'] == custom and value['frameless'] == custom, (value, config.read_text())
    assert Path(value['windowConfigPath']) == config, value
    return value

def disk_choice(custom):
    ini = configparser.ConfigParser()
    ini.optionxform = str
    ini.read(config)
    ini['Window']['WindowsStyleTitleBar'] = str(custom).lower()
    pending = config.with_suffix('.new')
    with pending.open('w') as output:
        ini.write(output, space_around_delimiters=False)
        output.flush()
        os.fsync(output.fileno())
    pending.replace(config)
    report.setdefault('diskChanges', []).append({'custom': custom, 'contents': config.read_text()})

def compositor_check(label, custom, pid):
    helper = os.environ.get('WINIXCOPY_COMPOSITOR_CHECK')
    if helper:
        time.sleep(.2)
        subprocess.run(['/usr/bin/python3', helper, str(pid), label, str(int(custom)), '0'], check=True, timeout=6)

payload = bytes(range(256)) * 4096
class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass
    def do_GET(self):
        self.send_response(200)
        self.send_header('Content-Length', str(len(payload)))
        self.end_headers()
        for offset in range(0, len(payload), 16384):
            self.wfile.write(payload[offset:offset + 16384])
            self.wfile.flush()
            time.sleep(.025)

with tempfile.TemporaryDirectory(prefix='winixcopy-titlebar-kio-') as temporary:
    folder = Path(temporary)
    with (folder / 'processes.log').open('w') as log, http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            old = subprocess.Popen([sys.executable, __file__, str(build), '--legacy'], stdout=log, stderr=log)
            processes.append(old)
            wait(lambda: bus.name_has_owner('org.winix.Copy'))
            before = config.read_bytes()
            result = cli({'autoClose': False, 'windowsStyleTitleBar': False})
            assert result.returncode != 0 and b'older version' in result.stderr, result
            assert config.read_bytes() == before
            assert not (config.parent / 'legacy-called').exists()
            print('PASS legacy success cannot silently accept a new window preference', flush=True)
            stop(old)

            viewer = subprocess.Popen([viewer_program, '--background'], stdout=log, stderr=log)
            processes.append(viewer)
            wait(lambda: bus.name_has_owner('org.winix.Copy'))
            pid = check_style(False)['pid']
            for arguments in (['--control','missing,cancel'],
                              ['--screenshot',str(folder/'missing-parent'/'out.png')]):
                rejected=subprocess.run([viewer_program,*arguments,'--background'],capture_output=True,timeout=5)
                assert rejected.returncode==1,('Rejected action reported success',arguments,rejected.returncode)
            invalid=subprocess.run([viewer_program,'--enable','--disable'],capture_output=True,timeout=5)
            assert invalid.returncode==2,invalid
            print('PASS CLI rejects failed controls/screenshots and conflicting actions',flush=True)
            qml = folder / 'Bridge.qml'
            qml.write_text('import QtQuick\nimport "' + (build / 'plasma').as_uri()
                           + '" as C\nQtObject { property QtObject forwarder: C.Forwarder {}; readonly property bool active: forwarder.active }')
            bridge = subprocess.Popen([build / 'winixcopy-bridge-host', qml], stdout=log, stderr=log)
            processes.append(bridge)
            wait(lambda: bus.name_has_owner('org.winix.CopyTestBridge'))
            bridge_api = dbus.Interface(bus.get_object('org.winix.CopyTestBridge', '/Host'), 'org.winix.CopyTestBridge1')
            wait(lambda: json.loads(bridge_api.Status())['active'])
            print('PASS disabled preference loads in the real background viewer', flush=True)

            for index, custom in enumerate((False, True, False)):
                if index:
                    disk_choice(custom)
                target = folder / ('copied-' + str(index) + '.bin')
                start = time.monotonic()
                transfer = subprocess.Popen(['kioclient', '--interactive', 'copy',
                    f'http://127.0.0.1:{server.server_port}/fixture-{index}.bin', target.as_uri()], stdout=log, stderr=log)
                processes.append(transfer)
                value = wait(lambda: status() if status()['jobs'] and status()['visible'] else None)
                elapsed = time.monotonic() - start
                assert elapsed < 2.5, ('new-copy presentation stalled', elapsed)
                check_style(custom)
                token = value['jobs'][0]['token']
                assert value['pid'] == pid
                compositor_check('native-copy-' + str(index), custom, pid)
                screenshot_folder = os.environ.get('WINIX_TITLEBAR_SHOTS')
                if screenshot_folder:
                    api().SaveScreenshot(str(Path(screenshot_folder) / ('copy-' + str(index) + '.png')))
                if index == 0:
                    for chosen in (True, False):
                        assert cli({'windowsStyleTitleBar': chosen}).returncode == 0
                        check_style(chosen)
                        assert any(job['token'] == token for job in status()['jobs'])
                assert transfer.wait(timeout=8) == 0
                assert hashlib.sha256(target.read_bytes()).digest() == hashlib.sha256(payload).digest()
                wait(lambda: any(job['token'] == token and job['state'] == 'stopped' for job in status()['jobs']))
                check_style(custom)
                report['samples'].append({'copy': index, 'custom': custom, 'firstVisibleSeconds': elapsed,
                                          'sha256': hashlib.sha256(payload).hexdigest(), 'pid': pid})
                api().Close()
                wait(lambda: not status()['jobs'] and not status()['visible'])
                print('PASS real KIO copy, mode ' + str(custom) + ', first visible %.3fs' % elapsed, flush=True)
            stop(viewer)
            restarted = subprocess.Popen([viewer_program, '--background'], stdout=log, stderr=log)
            processes.append(restarted)
            wait(lambda: bus.name_has_owner('org.winix.Copy'))
            assert check_style(False)['pid'] != pid
            assert cli({'autoClose': True}).returncode == 0
            assert check_style(False)['autoClose']
            assert api().ConfigureWindow(json.dumps({'autoClose': False}))
            assert not check_style(False)['autoClose']
            print('PASS native title bar survives hide/new-copy/restart and an old-property-only request', flush=True)
        except Exception:
            print(log.name, flush=True)
            log.flush()
            print(Path(log.name).read_text()[-4000:], flush=True)
            raise
        finally:
            for process in reversed(processes):
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=4)
                    except subprocess.TimeoutExpired:
                        process.kill()
            server.shutdown()
            output = os.environ.get('WINIXCOPY_PREFERENCES_REPORT')
            if output:
                Path(output).write_text(json.dumps(report, indent=2) + '\n')
