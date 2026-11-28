#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Run the adapter's user timestamp check against an isolated real X11 server."""
import os
import subprocess
import sys
import tempfile
from x11_session import x11_environment

with tempfile.TemporaryDirectory(prefix='winixcopy-x11-') as folder:
    env = os.environ | dict(XDG_RUNTIME_DIR=folder, LD_LIBRARY_PATH=os.pathsep.join(sys.argv[2:]))
    with x11_environment(env) as env:
        subprocess.run([sys.argv[1]], env=env, check=True, timeout=10)
