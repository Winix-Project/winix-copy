# SPDX-License-Identifier: GPL-3.0-or-later
"""A real isolated X11 server for desktop components needing an XCB connection."""
from contextlib import contextmanager
import os
import select
import subprocess
import tempfile


@contextmanager
def x11_environment(environment):
    read, write = os.pipe()
    with tempfile.TemporaryFile() as log:
        server = subprocess.Popen(['Xvfb', '-displayfd', str(write), '-screen', '0', '1280x1024x24', '-nolisten', 'tcp'], pass_fds=[write], stdout=log, stderr=log)
        os.close(write)
        try:
            if not select.select([read], [], [], 20)[0]:
                log.seek(0)
                raise RuntimeError('Isolated X11 server did not start: ' + log.read().decode(errors='replace'))
            display = os.read(read, 128).decode().strip()
            if not display.isdigit():
                log.seek(0)
                raise RuntimeError('Isolated X11 server failed: ' + log.read().decode(errors='replace'))
            yield environment | dict(DISPLAY=':' + display, QT_QPA_PLATFORM='xcb')
        finally:
            os.close(read)
            server.terminate()
            server.wait(timeout=5)
