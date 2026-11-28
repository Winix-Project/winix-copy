#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Validate native adapters and stage Debian dependency/license metadata."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

from capture_platform import native_identity
from package_capture import check, dependencies as bundle_dependencies

ROOT = Path(__file__).resolve().parent.parent


def adapters():
    if os.environ.get('WINIXCOPY_CAPTURE_BUNDLE'):
        return check(Path(os.environ['WINIXCOPY_CAPTURE_BUNDLE']) / 'runtime')
    libraries = {}
    for component, key in [('kio', 'WINIXCOPY_CAPTURE_LIBRARY'), ('jobwidgets', 'WINIXCOPY_JOB_BINDING_LIBRARY')]:
        value = os.environ.get(key)
        if not value:
            raise RuntimeError('Use tools/build-deb to prepare native adapters before dpkg-buildpackage.')
        library = Path(value)
        manifest = json.loads(library.with_name(library.name + '.json').read_text())
        if not library.is_file() or manifest.get('schema') != 1 or manifest.get('native') != native_identity(component):
            raise RuntimeError(f'The {component} adapter does not match the build environment.')
        libraries[component] = manifest
    return libraries


def stage(destination):
    manifests = adapters()
    document = destination / 'usr/share/doc/winix-copy/native-capture'
    document.mkdir(parents=True, exist_ok=True)
    if not os.environ.get('WINIXCOPY_CAPTURE_BUNDLE'):
        for component, manifest in manifests.items():
            name = manifest['native']['package'].split(':')[0]
            copyright = Path('/usr/share/doc') / name / 'copyright'
            shutil.copy2(copyright, document / (component + '-copyright'))
    (document / 'sources.json').write_text(json.dumps(manifests, indent=2) + '\n')
    baseline = (ROOT / 'cmake/WinixCopyDependencies.cmake').read_text()
    qt = re.search(r'WINIXCOPY_QT_MIN_VERSION\s+([\d.]+)', baseline)[1]
    kf = re.search(r'WINIXCOPY_KF_MIN_VERSION\s+([\d.]+)', baseline)[1]
    dependencies = f'libqt6core6t64 (>= {qt}), libkf6kiocore6 (>= {kf}), libkf6jobwidgets6 (>= {kf})'
    if os.environ.get('WINIXCOPY_CAPTURE_BUNDLE'):
        additional = bundle_dependencies(Path(os.environ['WINIXCOPY_CAPTURE_BUNDLE']) / 'runtime', 'apt')
        if additional:
            dependencies += ', ' + additional
    with (ROOT / 'debian/winix-copy.substvars').open('a') as file:
        file.write('winixcopy:floor=' + dependencies + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--stage', type=Path)
    args = parser.parse_args()
    if args.check:
        adapters()
    if args.stage:
        stage(args.stage)
