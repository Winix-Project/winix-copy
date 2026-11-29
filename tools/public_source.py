#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 JokanderX
# SPDX-License-Identifier: GPL-3.0-or-later
"""Inventory the current public worktree without reading private local evidence."""
from pathlib import Path
import subprocess

PRIVATE_FILES = {'README.old.md', 'TRASH-speed-experiments.md',
                 'debian/files', 'debian/debhelper-build-stamp'}
PRIVATE_DIRECTORIES = {'qa', 'work', 'dist', '.git', '.idea', '.vscode', '.ssh',
                       '__pycache__', '.pytest_cache', '.mypy_cache',
                       'CMakeFiles', '.debhelper'}
PRIVATE_SUFFIXES = {'.pyc', '.pyo', '.pyd', '.o', '.a', '.so', '.log', '.deb',
                    '.rpm', '.qcow2', '.vdi', '.vmdk', '.iso', '.pem', '.key',
                    '.swp', '.swo', '.substvars', '.debhelper'}


def private(name):
    path = Path(name)
    parts = path.parts
    return (not parts or path.is_absolute() or '..' in parts or name in PRIVATE_FILES
            or path.name.casefold() in {'agents.md', 'agents.override.md'}
            or any(part in PRIVATE_DIRECTORIES for part in parts)
            or name.startswith(('docs/evidence/', 'debian/winixcopy/', 'debian/winix-copy/'))
            or (len(parts) > 1 and parts[0].startswith(('build', 'install')))
            or path.suffix in PRIVATE_SUFFIXES or '.so.' in path.name
            or path.name in {'id_rsa', 'id_ed25519', 'CMakeCache.txt',
                             'compile_commands.json', '.DS_Store'}
            or (path.name.startswith('.env') and path.name != '.env.example'))


def inventory(root):
    root = Path(root)
    if (root / '.git').exists():
        raw = subprocess.check_output(
            ['git', '-C', str(root), 'ls-files', '--cached', '--others',
             '--exclude-standard', '-z'])
        names = set(item.decode('utf-8') for item in raw.split(b'\0') if item)
        # The initial index still contains retired names. Exports use current
        # files, while force-added private paths remain visible to the checker.
        return sorted(name for name in names
                      if (root / name).is_file() or (root / name).is_symlink())
    return sorted(str(p.relative_to(root)) for p in root.rglob('*')
                  if '.git' not in p.relative_to(root).parts
                  and (p.is_file() or p.is_symlink()))
