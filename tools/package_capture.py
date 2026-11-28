#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Maintainer-side export/merge of prebuilt capture pairs and native sources."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from capture_bundle import checked_directory, digest, family
from capture_platform import COMPONENTS

ROOT = Path(__file__).resolve().parent.parent


def check_common_sdk(backend):
    """Keep the shared application ABI at the oldest certified SDK branch."""
    release = dict(line.split('=', 1) for line in Path('/etc/os-release').read_text().splitlines() if '=' in line)
    os_id = release.get('ID', '').strip('"')
    os_version = release.get('VERSION_ID', '').strip('"')
    expected = ('ubuntu', '25.04', '6.8.', '6.12.') if backend == 'apt' else ('fedora', '41', '6.7.', '6.7.')
    if (os_id, os_version) != expected[:2]:
        raise RuntimeError('Build the common application in the original ' + expected[0] + ' ' + expected[1] + ' SDK')
    qt = subprocess.check_output(['pkg-config', '--modversion', 'Qt6Core'], text=True).strip()
    names = (['libkf6configcore6', 'libkf6guiaddons6', 'libkf6colorscheme6', 'libkf6windowsystem6']
             if backend == 'apt' else ['kf6-kconfig', 'kf6-kguiaddons', 'kf6-kcolorscheme', 'kf6-kwindowsystem'])
    frameworks = {}
    for name in names:
        command = (['dpkg-query', '-W', '-f=${Version}', name + ':amd64'] if backend == 'apt'
                   else ['rpm', '-q', '--qf', '%{VERSION}', name + '.x86_64'])
        frameworks[name] = subprocess.check_output(command, text=True).strip()
    if not qt.startswith(expected[2]) or any(not version.split(':')[-1].startswith(expected[3]) for version in frameworks.values()):
        raise RuntimeError('The common SDK has been upgraded; use Qt ' + expected[2] + 'x / Frameworks ' + expected[3] + 'x to preserve the oldest target ABI')
    return dict(distribution=os_id, release=os_version, qt=qt, frameworks=frameworks)


def read(path):
    return json.loads(path.read_text())


def save(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2, sort_keys=True) + '\n')


def code_digest():
    names = ['src/configfile.cpp', 'src/configfile.h', 'src/operationlog.cpp', 'src/operationlog.h',
             'src/logoutbox.cpp', 'src/logoutbox.h', 'src/logsettings.cpp', 'src/logsettings.h',
             'src/logprotocol.h', 'integrations/kio/capture.cpp', 'integrations/kio/capture.h',
             'integrations/kio/kio-copyjob.patch', 'integrations/kio/kio-operations.patch',
             'integrations/kio/kjobwidgets-log-binding.patch', 'tools/capture_build.py']
    result = hashlib.sha256()
    for name in names:
        result.update(name.encode())
        result.update((ROOT / name).read_bytes())
    return result.hexdigest()


def export(identifier, libraries, output):
    if not re.fullmatch(r'[a-z0-9][a-z0-9._-]*', identifier):
        raise RuntimeError('Invalid component identifier')
    catalog_path = output / 'runtime/bundle.json'
    if catalog_path.exists():
        raise RuntimeError('Export to a new bundle directory')
    entry = dict(id=identifier, directory='variants/' + identifier, native={}, compatibility={},
                 sha256={}, provenance={}, dependencies={}, capture_code_sha256=code_digest())
    directory = output / 'runtime' / entry['directory']
    directory.mkdir(parents=True)
    for component, library in libraries.items():
        manifest = read(library.with_name(library.name + '.json'))
        if manifest.get('schema') != 1:
            raise RuntimeError('Missing native capture build identity')
        native = manifest['native']
        roots = [parent for parent in library.parents if (parent / 'ready.json').is_file()]
        if len(roots) != 1:
            raise RuntimeError('Cannot locate the corresponding prepared native sources')
        generation = roots[0]
        name = 'lib' + COMPONENTS[component][2] + '.so.6'
        target = directory / name
        shutil.copy2(library.resolve(), target)
        subprocess.run(['strip', '--strip-unneeded', str(target)], check=True)
        entry['native'][component] = native
        entry['compatibility'][component] = family(native)
        entry['sha256'][name] = digest(target)
        entry['provenance'][component] = manifest
        notices = output / 'notices' / identifier / component
        notices.mkdir(parents=True)
        if native['backend'] == 'apt':
            copyright = Path('/usr/share/doc') / native['package'].split(':')[0] / 'copyright'
            shutil.copy2(copyright, notices / 'copyright')
        licenses = generation / 'source/LICENSES'
        if licenses.is_dir():
            shutil.copytree(licenses, notices / 'LICENSES')
        inputs = output / 'sources' / identifier / component
        shutil.copytree(generation / 'sources', inputs)
        entry['provenance'][component]['source_inputs'] = {
            path.name: digest(path) for path in sorted(inputs.iterdir()) if path.is_file()}
    backend = entry['native']['kio']['backend']
    if backend != entry['native']['jobwidgets']['backend']:
        raise RuntimeError('Mixed packaging backends in a native pair')
    if backend == 'apt':
        with tempfile.TemporaryDirectory(prefix='winixcopy-dependencies-') as folder:
            work = Path(folder)
            (work / 'debian').mkdir()
            (work / 'debian/control').write_text('Source: winixcopy\n\nPackage: winixcopy\nArchitecture: any\nDescription: Private capture dependency check\n')
            result = subprocess.run(['dpkg-shlibdeps', '-O', *['-e' + str(directory / name) for name in entry['sha256']]],
                                    cwd=work, capture_output=True, text=True, check=True)
            entry['dependencies']['apt'] = result.stdout.strip().removeprefix('shlibs:Depends=')
    else:
        dependencies = set()
        for name in entry['sha256']:
            result = subprocess.run(['/usr/lib/rpm/rpmdeps', '--requires', str(directory / name)],
                                    capture_output=True, text=True, check=True)
            dependencies.update(result.stdout.splitlines())
        entry['dependencies']['dnf'] = sorted(value for value in dependencies
            if not value.startswith(('libKF6KIOCore.so.6', 'libKF6JobWidgets.so.6')))
    save(output / 'notices' / identifier / 'provenance.json', entry)
    save(catalog_path, dict(schema=1, variants=[entry]))
    print(output)


def check(root, rehash=False):
    catalog = read(root / 'bundle.json')
    if catalog.get('schema') != 1 or not catalog.get('variants'):
        raise RuntimeError('Empty or unsupported capture catalog')
    identifiers = set()
    code = set()
    backends = set()
    for entry in catalog['variants']:
        if not re.fullmatch(r'[a-z0-9][a-z0-9._-]*', entry['id']):
            raise RuntimeError('Invalid component identifier')
        if entry['id'] in identifiers:
            raise RuntimeError('Duplicate component identity')
        identifiers.add(entry['id'])
        code.add(entry['capture_code_sha256'])
        backends.add(entry['compatibility']['kio']['backend'])
        if rehash:
            directory = root / entry['directory']
            for name in entry['sha256']:
                entry['sha256'][name] = digest(directory / name)
        checked_directory(root, entry)
    if len(code) != 1 or len(backends) != 1:
        raise RuntimeError('The bundle mixes capture implementations or package platforms')
    if rehash:
        save(root / 'bundle.json', catalog)
    return catalog


def check_sources(bundle):
    """Require the complete corresponding native inputs before redistribution."""
    catalog = check(bundle / 'runtime')
    for entry in catalog['variants']:
        if not (bundle / 'notices' / entry['id'] / 'provenance.json').is_file():
            raise RuntimeError('Missing native capture provenance notices')
        for component in COMPONENTS:
            inputs = entry['provenance'][component].get('source_inputs')
            if not inputs:
                raise RuntimeError('Missing corresponding native source inputs')
            for name, expected in inputs.items():
                if Path(name).name != name:
                    raise RuntimeError('Invalid native source input filename')
                path = bundle / 'sources' / entry['id'] / component / name
                if not path.is_file() or digest(path) != expected:
                    raise RuntimeError('Corresponding native source integrity failure: ' + str(path))
    return catalog


def merge(output, inputs):
    if output.exists():
        raise RuntimeError('Merge output must be new')
    output.mkdir(parents=True)
    variants = []
    for source in inputs:
        catalog = check_sources(source)
        for entry in catalog['variants']:
            directory = output / 'runtime' / entry['directory']
            shutil.copytree(source / 'runtime' / entry['directory'], directory)
            for area in ['notices', 'sources']:
                shutil.copytree(source / area / entry['id'], output / area / entry['id'])
            variants.append(entry)
    save(output / 'runtime/bundle.json', dict(schema=1, variants=variants))
    check(output / 'runtime')
    print(output)


def upper(version):
    parts = list(map(int, version.split('.')))
    parts[-1] += 1
    return '.'.join(map(str, parts))


def dependencies(root, backend):
    catalog = check(root)
    requirements = set()
    rpm_groups = {}
    apt_common = set()
    if backend == 'apt':
        # Every bundled pair needs this shared runtime floor. Factor it once;
        # only additional requirements of newer pairs need family guards.
        apt_common = set.intersection(*[
            {value for value in entry['dependencies']['apt'].split(', ') if value}
            for entry in catalog['variants']])
        requirements.update(apt_common)
    for entry in catalog['variants']:
        compatibility = entry['compatibility']
        if backend == 'apt':
            outside = []
            for name in COMPONENTS:
                package = COMPONENTS[name][0]
                version = compatibility[name]['upstream']
                outside += [package + ' (<< ' + version + ')', package + ' (>= ' + upper(version) + ')']
            for value in set(entry['dependencies']['apt'].split(', ')) - apt_common:
                if value:
                    requirements.add(' | '.join([*outside, value]))
        else:
            inside = []
            for name in COMPONENTS:
                package = COMPONENTS[name][1] + '(x86-64)'
                version = compatibility[name]['upstream']
                inside += [package + ' >= ' + version, package + ' < ' + upper(version)]
            condition = '(' + ' and '.join(inside) + ')'
            rpm_groups.setdefault(condition, []).append(set(entry['dependencies']['dnf']))
    for condition, variants in rpm_groups.items():
        # Same-family variants are alternatives. Requiring their union would
        # make a newer SDK's Qt/glibc symbols mandatory on the oldest target.
        common = set.intersection(*variants)
        for value in common:
            requirements.add('(' + value + ' if ' + condition + ')')
        alternatives = [variant - common for variant in variants]
        if all(alternatives):
            terms = ['(' + ' and '.join(sorted(value)) + ')' if len(value) > 1 else next(iter(value))
                     for value in alternatives]
            expression = '(' + ' or '.join(terms) + ')'
            requirements.add('(' + expression + ' if ' + condition + ')')
    return (', ' if backend == 'apt' else '\n').join(sorted(requirements))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='action', required=True)
    p = sub.add_parser('export')
    p.add_argument('--id', required=True)
    p.add_argument('--kio', required=True, type=Path)
    p.add_argument('--jobwidgets', required=True, type=Path)
    p.add_argument('--output', required=True, type=Path)
    p = sub.add_parser('merge')
    p.add_argument('--output', required=True, type=Path)
    p.add_argument('inputs', nargs='+', type=Path)
    p = sub.add_parser('check-sdk')
    p.add_argument('backend', choices=['apt', 'dnf'])
    for action in ['check', 'rehash', 'apt-dependencies', 'dnf-dependencies']:
        p = sub.add_parser(action)
        p.add_argument('root', type=Path)
    args = parser.parse_args()
    if args.action == 'export':
        export(args.id, {'kio': args.kio, 'jobwidgets': args.jobwidgets}, args.output)
    elif args.action == 'merge':
        merge(args.output, args.inputs)
    elif args.action == 'check-sdk':
        print(json.dumps(check_common_sdk(args.backend), indent=2))
    elif args.action in ['check', 'rehash']:
        print(json.dumps(check(args.root, rehash=args.action == 'rehash'), indent=2))
    else:
        print(dependencies(args.root, 'apt' if args.action == 'apt-dependencies' else 'dnf'))


if __name__ == '__main__':
    main()
