#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Select an installed, precompiled logging pair. No downloads or compilation."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

from capture_platform import COMPONENTS, native_identity, verify_capture


def upstream(identity):
    """Retain the upstream family independently of packaging revisions."""
    version = identity['version']
    if identity['backend'] == 'dnf':
        version = version.rsplit('-', 2)[-2]
    version = version.split(':', 1)[-1].split('-', 1)[0]
    match = re.fullmatch(r'(\d+(?:\.\d+)+)(?:\+(?:dfsg|ds)\d*)?', version)
    if not match:
        raise RuntimeError('Unrecognized native library version: ' + version)
    return match[1]


def source_name(identity):
    return identity['source'] if identity['backend'] == 'apt' else identity['version'].rsplit('-', 2)[0]


def family(identity):
    return dict(backend=identity['backend'], source=source_name(identity), upstream=upstream(identity))


def rpm_distribution(identity):
    match = re.search(r'\.fc(\d+)(?:\D|$)', identity['version']) if identity['backend'] == 'dnf' else None
    return match[1] if match else ''


def digest(path):
    with path.open('rb') as file:
        return hashlib.file_digest(file, 'sha256').hexdigest()


def checked_directory(root, entry):
    relative = Path(entry['directory'])
    if relative.is_absolute() or '..' in relative.parts:
        raise RuntimeError('Invalid installed capture directory')
    directory = (root / relative).resolve(strict=True)
    if not directory.is_relative_to(root.resolve()):
        raise RuntimeError('Capture directory escapes the installed bundle')
    for _, _, target in COMPONENTS.values():
        name = 'lib' + target + '.so.6'
        library = directory / name
        if not library.is_file() or digest(library) != entry['sha256'][name]:
            raise RuntimeError('Installed capture integrity check failed: ' + name)
    return directory


def select(prefix, root, identities=None, *, check_loader=True):
    """Select an intact pair for an explicitly packaged upstream family.

    A distribution revision change alone does not request a rebuild. New
    upstream families require an update containing an appropriate prebuilt pair.
    """
    identities = identities or {name: native_identity(name) for name in COMPONENTS}
    catalog_path = root / 'bundle.json'
    if not catalog_path.is_file():
        # Developer source installs may provide one locally built pair. This
        # never starts a compiler or selects previous user-cache builds.
        verify_capture(root)
        return root
    catalog = json.loads(catalog_path.read_text())
    if catalog.get('schema') != 1 or not isinstance(catalog.get('variants'), list):
        raise RuntimeError('Unsupported prebuilt capture catalog')
    matches = []
    for entry in catalog['variants']:
        if all(entry['compatibility'].get(name) == family(identity) for name, identity in identities.items()):
            exact = all(entry['native'].get(name) == identity for name, identity in identities.items())
            same_distribution = all(rpm_distribution(entry['native'][name]) == rpm_distribution(identity)
                                    for name, identity in identities.items())
            matches.append((not exact, not same_distribution, entry['id'], entry))
    failures = []
    for _, _, _, entry in sorted(matches):
        try:
            directory = checked_directory(root, entry)
            if check_loader:
                helper = prefix / 'libexec/winixcopy/winix-copy-capture-check'
                if not helper.is_file():
                    raise RuntimeError('Installed capture loader check is missing')
                env = {key: value for key, value in os.environ.items() if key != 'LD_LIBRARY_PATH'}
                env['LD_LIBRARY_PATH'] = str(directory)
                result = subprocess.run([str(helper), str(directory)], env=env, capture_output=True,
                                        text=True, timeout=15)
                if result.returncode:
                    raise RuntimeError(result.stderr.strip() or 'Native library loader rejected this component')
            return directory
        except (OSError, ValueError, KeyError, RuntimeError, subprocess.SubprocessError) as error:
            failures.append(str(error))
    native = ', '.join(name + ' ' + upstream(value) for name, value in identities.items())
    detail = '; '.join(failures) if failures else 'no installed component covers this upstream family'
    raise RuntimeError('Detailed logging needs a compatible prebuilt Winix Copy package (' + native + '): ' + detail)
