#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Native source identities shared by adapter builds and their launch guard."""
import argparse
import json
from pathlib import Path
import platform
import shutil
import subprocess

COMPONENTS = {
    'kio': ('libkf6kiocore6', 'kf6-kio-core-libs', 'KF6KIOCore'),
    'jobwidgets': ('libkf6jobwidgets6', 'kf6-kjobwidgets', 'KF6JobWidgets'),
}


def output(command):
    return subprocess.check_output(command, text=True, stderr=subprocess.DEVNULL).strip()


def native_identity(component):
    deb, rpm, target = COMPONENTS[component]
    machine = platform.machine()
    deb_arch = {'x86_64': 'amd64', 'aarch64': 'arm64', 'i686': 'i386'}.get(machine)
    if shutil.which('dpkg-query'):
        try:
            fields = output([
                'dpkg-query', '-W', '-f=${binary:Package}\t${source:Package}\t${source:Version}', deb + (':' + deb_arch if deb_arch else ''),
            ])
        except subprocess.CalledProcessError:
            # A foreign package tool may be installed without owning KDE.
            pass
        else:
            package, source, version = fields.split('\t')
            return dict(backend='apt', package=package, source=source, version=version, target=target)
    if shutil.which('rpm'):
        sources = set(output(['rpm', '-q', '--qf', '%{SOURCERPM}\n', rpm + '.' + machine]).splitlines())
        if len(sources) != 1:
            raise RuntimeError(f'Native package transaction in progress for {rpm}')
        source = sources.pop()
        if not source.endswith('.src.rpm'):
            raise RuntimeError(f'No native source package recorded for {rpm}')
        return dict(backend='dnf', package=rpm, source=source, version=source[:-8], target=target)
    raise RuntimeError('Detailed capture needs an APT or RPM native package environment.')


def verify_capture(directory):
    for component, (_, _, target) in COMPONENTS.items():
        library = directory / f'lib{target}.so.6'
        manifest = json.loads(library.with_name(library.name + '.json').read_text())
        native = native_identity(component)
        if manifest.get('schema') != 1 or manifest.get('native') != native:
            raise RuntimeError(
                f'{target} changed since this adapter was built. Rebuild the adapters with '
                'tools/build-log-capture and tools/build-job-binding, then reinstall. '
                'There is no fixed distribution version requirement.'
            )
        if not library.is_file():
            raise RuntimeError(f'Missing capture library: {library}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', type=Path, required=True)
    args = parser.parse_args()
    try:
        verify_capture(args.check)
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f'Winix Copy: {error}\n')
