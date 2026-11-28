#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify and retain the exact native adapter provenance and license inputs."""
import argparse
import json
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
from capture_platform import COMPONENTS, native_identity


def stage(destination, capture_root):
    document = destination / 'usr/share/winixcopy/licenses/native-capture'
    document.mkdir(parents=True, exist_ok=True)
    manifests = {}
    for name, (_, _, target) in COMPONENTS.items():
        artifact = json.loads((capture_root / name / 'artifact.json').read_text())
        library = Path(artifact['library'])
        manifest = json.loads(library.with_name(library.name + '.json').read_text())
        if manifest.get('schema') != 1 or manifest['native'] != native_identity(name):
            raise RuntimeError('Adapter source identity does not match the RPM build environment')
        roots = [p for p in library.parents if (p / 'ready.json').is_file()]
        if len(roots) != 1:
            raise RuntimeError('Cannot find prepared native source provenance')
        licenses = roots[0] / 'source/LICENSES'
        if not licenses.is_dir():
            raise RuntimeError('Native source license notices are missing')
        shutil.copytree(licenses, document / name)
        manifests[name] = manifest
    (document / 'sources.json').write_text(json.dumps(manifests, indent=2) + '\n')
    # These are imported modules, not executable scripts. Leave their source
    # readable across Python releases without shipping version-bound bytecode.
    for folder in [destination / 'usr/lib64/winixcopy/capture', destination / 'usr/share/winixcopy/capture-sdk/tools']:
        for path in folder.glob('*.py'):
            text = path.read_text()
            if text.startswith('#!'):
                path.write_text(text.split('\n', 1)[1])
    copies = {}
    for path in document.rglob('*'):
        if not path.is_file():
            continue
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        if digest in copies:
            path.unlink()
            os.link(copies[digest], path)
        else:
            copies[digest] = path
    for folder in ['usr/bin', 'usr/lib64/winixcopy', 'usr/libexec/winixcopy']:
        for path in (destination / folder).rglob('*'):
            if path.is_file():
                with path.open('rb') as file:
                    elf = file.read(4) == b'\x7fELF'
                if elf:
                    subprocess.run(['strip', '--strip-unneeded', str(path)], check=True)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stage', required=True, type=Path)
    p.add_argument('--capture-root', required=True, type=Path)
    a = p.parse_args()
    stage(a.stage, a.capture_root)
