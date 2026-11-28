#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Use authenticated native source indices without editing system APT settings."""
import json
import os
from pathlib import Path
import re
import subprocess


def repository_uri(value):
    # APT policy prints mirror+file:/path, while deb822 retains :///path.
    return re.sub(r'^([A-Za-z][A-Za-z0-9+.-]*):/+', r'\1:/', value.rstrip('/'))


def native_repository(package):
    version = subprocess.check_output(['dpkg-query', '-W', '-f=${Version}', package], text=True).strip()
    policy = subprocess.check_output(['apt-cache', 'policy', package], text=True, env=os.environ | {'LC_ALL': 'C'})
    installed = False
    for line in policy.splitlines():
        match = re.match(r'^\s*(?:\*\*\*\s*)?(\d[^\s]*)\s+\d+\s*$', line)
        if match:
            installed = match[1] == version
            continue
        match = re.match(r'^\s*\d+\s+([A-Za-z][A-Za-z0-9+.-]*:/\S+)\s+(\S+)\s+\S+\s+Packages\s*$', line)
        if installed and match:
            suite, component = match[2].split('/', 1)
            return match[1].rstrip('/'), suite, component
    raise RuntimeError(f'No enabled native repository contains installed {package} {version}')


def source_entry(uri, suite, component, sources=Path('/etc/apt')):
    for path in sorted((sources / 'sources.list.d').glob('*.sources')):
        for block in re.split(r'\n\s*\n', path.read_text()):
            fields = {}
            for line in block.splitlines():
                if line and not line[0].isspace() and not line.startswith('#') and ':' in line:
                    key, value = line.split(':', 1)
                    fields[key.lower()] = value.strip()
            if fields.get('enabled', '').lower() == 'no' or 'deb' not in fields.get('types', '').split():
                continue
            matching = [u for u in fields.get('uris', '').split() if repository_uri(u) == repository_uri(uri)]
            if not matching or suite not in fields.get('suites', '').split() or component not in fields.get('components', '').split():
                continue
            for field, value in [('Types', 'deb-src'), ('URIs', matching[0]), ('Suites', suite), ('Components', component)]:
                block = re.sub(r'^' + field + r':[^\n]*(?:\n[ \t][^\n]*)*', field + ': ' + value, block, flags=re.M | re.I)
            return block.strip() + '\n'
    legacy = [sources / 'sources.list', *sorted((sources / 'sources.list.d').glob('*.list'))]
    for path in legacy:
        if not path.is_file():
            continue
        for line in path.read_text().splitlines():
            match = re.match(r'^\s*deb\s+(?:\[([^]]*)\]\s+)?(\S+)\s+(\S+)\s+([^#]+)', line)
            if not match or repository_uri(match[2]) != repository_uri(uri) or match[3] != suite or component not in match[4].split():
                continue
            entry = f'Types: deb-src\nURIs: {match[2]}\nSuites: {suite}\nComponents: {component}\n'
            keyring = re.search(r'(?:^|\s)signed-by=(\S+)', match[1] or '')
            if keyring:
                entry += 'Signed-By: ' + keyring[1] + '\n'
            return entry
    raise RuntimeError('Cannot derive authenticated native source settings from the configured binary repository')


def apt_command(native, work):
    directory = work / 'apt'
    directory.mkdir(parents=True, exist_ok=True)
    entry = source_entry(*native_repository(native['package']))
    (directory / 'native.sources').write_text(entry)
    for folder in ('lists/partial', 'cache/archives/partial'):
        (directory / folder).mkdir(parents=True, exist_ok=True)
    config = directory / 'apt.conf'
    config.write_text(
        '#clear APT::Update::Post-Invoke;\n#clear APT::Update::Post-Invoke-Success;\n'
        'Dir::Etc::sourcelist ' + json.dumps(str(directory / 'native.sources')) + ';\n'
        'Dir::Etc::sourceparts "-";\n'
        'Dir::State::lists ' + json.dumps(str(directory / 'lists')) + ';\n'
        'Dir::Cache ' + json.dumps(str(directory / 'cache')) + ';\n'
        'Acquire::Languages "none";\n')
    command = ['apt-get', '-c', str(config)]
    subprocess.run([*command, 'update'], check=True)
    return command
