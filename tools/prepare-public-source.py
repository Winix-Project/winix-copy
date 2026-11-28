#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Export the checked public file list, excluding private local development data."""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile

ROOT = Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location('publication_check', ROOT / 'tools/check-public-source.py')
checker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checker)

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output', required=True, type=Path)
    p.add_argument('--archive', type=Path)
    p.add_argument('--git', action='store_true', help='Initialize an empty main branch in the export; do not commit or publish')
    args = p.parse_args()
    destination = args.output.absolute()
    if destination.exists() or destination.is_symlink(): p.error('Refusing an existing destination')
    if args.archive and args.archive.exists(): p.error('Refusing an existing archive')
    report = checker.check(ROOT)
    if report['errors']:
        print(json.dumps(report, indent=2))
        raise SystemExit('Public-source checks failed; nothing exported')
    names = checker.inventory(ROOT)
    manifest = {}
    destination.mkdir(parents=True)
    for name in names:
        source, target = ROOT / name, destination / name
        if source.is_symlink(): raise RuntimeError('Refusing source symlink: ' + name)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target, follow_symlinks=False)
        manifest[name] = hashlib.sha256(target.read_bytes()).hexdigest()
    (destination / '.public-source-manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    exported = checker.check(destination)
    if exported['errors']: raise RuntimeError(json.dumps(exported, indent=2))
    if args.archive:
        args.archive.parent.mkdir(parents=True, exist_ok=True)
        def normalize(info):
            info.uid = info.gid = 0
            info.uname = info.gname = ''
            info.mtime = int(os.environ.get('SOURCE_DATE_EPOCH', '0'))
            info.mode = 0o755 if info.isdir() or info.mode & 0o111 else 0o644
            info.pax_headers = {}
            return info
        with tarfile.open(args.archive, 'x:xz') as archive:
            archive.add(destination, arcname='WinixCopy', filter=normalize)
    if args.git: subprocess.run(['git', 'init', '-b', 'main', str(destination)], check=True)
    print(json.dumps({'exported_files': len(names), 'output': str(destination),
                      'archive': str(args.archive) if args.archive else None, 'published': False}, indent=2))

if __name__ == '__main__': main()
