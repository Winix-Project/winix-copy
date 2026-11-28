#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compatibility entry point for installed prebuilt capture selection.

No SDK, compiler, source acquisition, background child, timer or user-cache
generation is used. Older ensure/kick callers only validate the installed pair.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

from capture_bundle import select


def status_path():
    desktop = Path(os.environ.get('WINIXEXPLORER_DESKTOP_STATE_HOME', ''))
    state = Path(os.environ.get('XDG_STATE_HOME', ''))
    base = desktop if desktop.is_absolute() else state if state.is_absolute() else Path.home() / '.local/state'
    return base / 'winixcopy/capture-status.json'


def publish_status(state, **details):
    path = status_path()
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(mode='w', dir=path.parent, delete=False) as file:
        temporary = Path(file.name)
        json.dump(dict(state=state, updated=int(time.time()), mode='prebuilt', **details), file, indent=2)
        file.write('\n')
    temporary.replace(path)


def selected(prefix, builtin):
    try:
        directory = select(prefix, builtin)
        publish_status('ready', directory=str(directory))
        return directory
    except (OSError, ValueError, KeyError, TypeError, RuntimeError, subprocess.SubprocessError) as error:
        publish_status('unavailable', error=str(error))
        return None


def kick(prefix, builtin, environment=None):
    # Retained for old integrations; no asynchronous process is started.
    return selected(prefix, builtin)


def ensure(prefix, builtin):
    return selected(prefix, builtin)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--prefix', type=Path, required=True)
    parser.add_argument('--builtin', type=Path, required=True)
    parser.add_argument('--ensure', action='store_true')
    parser.add_argument('--install-monitor', action='store_true', help=argparse.SUPPRESS)
    args = parser.parse_args()
    # This obsolete option no longer installs or starts a service.
    if args.ensure or args.install_monitor:
        ensure(args.prefix, args.builtin)


if __name__ == '__main__':
    main()
