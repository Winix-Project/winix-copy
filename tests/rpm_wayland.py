#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Run the installed package checks on a real isolated KWin Wayland compositor."""
import argparse
from contextlib import ExitStack
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import time
import tempfile
from x11_session import x11_environment

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('package', type=Path)
parser.add_argument('profile', type=Path)
parser.add_argument('--inner', action='store_true')
parser.add_argument('--driver', type=Path)
parser.add_argument('--compositor', choices=['kwin', 'kwin-x11', 'weston'], default='kwin')
args = parser.parse_args()
root = args.profile.resolve()
root.mkdir(parents=True, exist_ok=True)

if not args.inner:
    runtime = tempfile.TemporaryDirectory(prefix='wc-wl-')
    env = os.environ.copy()
    env['XDG_RUNTIME_DIR'] = runtime.name
    (root / 'runtime-location.txt').write_text(runtime.name + '\n')
    for kind in ('CONFIG', 'DATA', 'STATE', 'CACHE'):
        path = root / kind.lower()
        path.mkdir(mode=0o700, exist_ok=True)
        env['XDG_' + kind + ('_DIR' if kind == 'RUNTIME' else '_HOME')] = str(path)
    env.update(QT_QUICK_BACKEND='software', QT_FORCE_STDERR_LOGGING='1',
               QT_NO_XDG_DESKTOP_PORTAL='1', NO_AT_BRIDGE='1', QT_ACCESSIBILITY='0',
               WINIXCOPY_LOG_DIRECTORY=str(root / 'logs'), LIBGL_ALWAYS_SOFTWARE='1')
    result = subprocess.run(['dbus-run-session', '--', sys.executable, __file__,
                             str(args.package.resolve()), str(root), '--inner', '--compositor', args.compositor,
                             *(['--driver', str(args.driver.resolve())] if args.driver else [])],
                            env=env, timeout=160)
    runtime.cleanup()
    raise SystemExit(result.returncode)

env = os.environ | {'QT_QPA_PLATFORM': 'offscreen'}
with ExitStack() as stack, (root / 'kwin.log').open('w') as log:
    if args.compositor == 'kwin-x11':
        env = stack.enter_context(x11_environment(env))
    command = (['kwin_wayland', *(['--x11-display', env['DISPLAY']] if args.compositor == 'kwin-x11' else ['--virtual']), '--no-lockscreen', '--no-global-shortcuts',
                '--socket', 'winixcopy-qa', '--width', '1280', '--height', '800']
               if args.compositor.startswith('kwin') else
               ['weston', '--backend=headless-backend.so', '--use-pixman', '--idle-time=0',
                '--socket=winixcopy-qa', '--width=1280', '--height=800'])
    compositor = subprocess.Popen(command,
                                  env=env, stdout=log, stderr=log, start_new_session=True)
    try:
        socket = Path(env['XDG_RUNTIME_DIR']) / 'winixcopy-qa'
        end = time.monotonic() + 30
        while not socket.is_socket():
            if compositor.poll() is not None or time.monotonic() >= end:
                raise RuntimeError('Native KWin startup failed: ' + (root / 'kwin.log').read_text()[-6000:])
            time.sleep(.1)
        env.update(QT_QPA_PLATFORM='wayland', WAYLAND_DISPLAY='winixcopy-qa',
                   XDG_CURRENT_DESKTOP='KDE', KDE_FULL_SESSION='true')
        # The private bus was created before KWin's display existed. Its D-Bus
        # activated viewer must receive the same display as the direct clients.
        subprocess.run(['dbus-update-activation-environment', 'WAYLAND_DISPLAY',
                        'QT_QPA_PLATFORM', 'XDG_CURRENT_DESKTOP', 'KDE_FULL_SESSION'],
                       env=env, check=True)
        print('PASS real ' + args.compositor + ' Wayland compositor created its isolated display socket', flush=True)
        with (root / 'session.log').open('w') as output:
            result = subprocess.run([sys.executable, str(Path(__file__).with_name('rpm_smoke.py')),
                                     str(args.package.resolve()), str(root), '--inner',
                                     *(['--driver', str(args.driver.resolve())] if args.driver else [])],
                                    env=env, stdout=output, stderr=output, timeout=120)
        print((root / 'session.log').read_text()[-12000:], flush=True)
    finally:
        if compositor.poll() is None:
            os.killpg(compositor.pid, signal.SIGTERM)
            try:
                compositor.wait(timeout=8)
            except subprocess.TimeoutExpired:
                os.killpg(compositor.pid, signal.SIGKILL)
                compositor.wait(timeout=5)
raise SystemExit(result.returncode)
