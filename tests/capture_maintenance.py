#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Prebuilt capture selection must retain complete pairs and never start a builder."""
import copy
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import capture_bundle as bundle
import capture_maintenance as maintenance

class PrebuiltSelection(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='winixcopy-prebuilt-test-')
        self.addCleanup(self.temp.cleanup)
        self.prefix = Path(self.temp.name)
        self.root = self.prefix / 'lib/winixcopy/capture'
        self.directory = self.root / 'variants/ubuntu-6.12'
        self.directory.mkdir(parents=True)
        self.native = {
            'kio': dict(backend='apt', package='libkf6kiocore6:amd64', source='kf6-kio', version='6.12.0-0ubuntu2', target='KF6KIOCore'),
            'jobwidgets': dict(backend='apt', package='libkf6jobwidgets6:amd64', source='kf6-kjobwidgets', version='6.12.0-0ubuntu2', target='KF6JobWidgets'),
        }
        hashes = {}
        for name in ('libKF6KIOCore.so.6', 'libKF6JobWidgets.so.6'):
            (self.directory / name).write_bytes(('fixture-' + name).encode())
            hashes[name] = bundle.digest(self.directory / name)
        self.entry = dict(id='ubuntu-6.12', directory='variants/ubuntu-6.12', native=self.native,
                          compatibility={k:bundle.family(v) for k,v in self.native.items()}, sha256=hashes)
        self.save()
        self.patch_environment = patch.dict(os.environ, XDG_STATE_HOME=str(self.prefix/'state'),
                                             WINIXEXPLORER_DESKTOP_STATE_HOME='')
        self.patch_environment.start()
        self.addCleanup(self.patch_environment.stop)

    def save(self):
        (self.root/'bundle.json').write_text(json.dumps(dict(schema=1, variants=[self.entry])))

    def select(self, native=None):
        return bundle.select(self.prefix, self.root, native or self.native, check_loader=False)

    def test_packaging_revision_keeps_the_complete_installed_pair(self):
        revised=copy.deepcopy(self.native)
        for value in revised.values(): value['version']='6.12.0-0ubuntu2.1'
        self.assertEqual(self.select(revised), self.directory)
        self.assertFalse((self.prefix/'cache').exists())

    def test_new_upstream_family_needs_an_explicit_component(self):
        revised=copy.deepcopy(self.native)
        revised['kio']['version']='6.13.0-1'
        with self.assertRaisesRegex(RuntimeError,'prebuilt'):
            self.select(revised)

    def test_pair_integrity_failure_never_activates_half_a_pair(self):
        (self.directory/'libKF6JobWidgets.so.6').write_bytes(b'damaged')
        with self.assertRaisesRegex(RuntimeError,'integrity'):
            self.select()

    def test_catalog_cannot_escape_the_installed_directory(self):
        self.entry['directory']='../external'
        self.save()
        with self.assertRaisesRegex(RuntimeError,'directory'):
            self.select()

    def test_unsupported_system_reports_unavailable_without_background_processes(self):
        revised=copy.deepcopy(self.native)
        revised['kio']['version']='6.99.0-1'
        with patch.object(bundle,'native_identity',side_effect=lambda key:revised[key]), \
             patch('subprocess.Popen',side_effect=AssertionError('runtime must not spawn a builder')):
            self.assertIsNone(maintenance.ensure(self.prefix,self.root))
            self.assertIsNone(maintenance.kick(self.prefix,self.root))
        status=json.loads(maintenance.status_path().read_text())
        self.assertEqual(status['state'],'unavailable')
        self.assertEqual(status['mode'],'prebuilt')
        self.assertIn('6.99.0',status['error'])
        self.assertFalse((self.prefix/'cache').exists())

    def test_rpm_source_versions_are_classified_without_release_pins(self):
        native=dict(backend='dnf',package='kf6-kio-core-libs',source='kf6-kio-6.32.0-1.fc44.src.rpm',
                    version='kf6-kio-6.32.0-1.fc44',target='KF6KIOCore')
        revised=native|dict(source='kf6-kio-6.32.0-2.fc44.src.rpm',version='kf6-kio-6.32.0-2.fc44')
        self.assertEqual(bundle.family(native),bundle.family(revised))

    def test_snapshots_and_prereleases_are_not_assumed_to_be_stable_families(self):
        native=self.native['kio']
        for version in ['6.12.0~rc1-1', '6.12.0+git20261127-1']:
            with self.subTest(version=version), self.assertRaises(RuntimeError):
                bundle.upstream(native|dict(version=version))
        self.assertEqual(bundle.upstream(native|dict(version='1:6.12.0+dfsg2-1')), '6.12.0')

    def test_rpm_revision_update_prefers_its_native_distribution_variant(self):
        entries=[]
        for release in ['42','44']:
            entry=copy.deepcopy(self.entry)
            entry['id']='fedora'+release
            entry['directory']='variants/'+entry['id']
            directory=self.root/entry['directory'];directory.mkdir()
            for name in entry['sha256']:
                (directory/name).write_bytes((self.directory/name).read_bytes())
            for component,value in entry['native'].items():
                source='kf6-kio' if component=='kio' else 'kf6-kjobwidgets'
                value.update(backend='dnf',package=source,source=source+'-6.25.0-1.fc'+release+'.src.rpm',
                             version=source+'-6.25.0-1.fc'+release)
            entry['compatibility']={key:bundle.family(value) for key,value in entry['native'].items()}
            entries.append(entry)
        revised=copy.deepcopy(entries[1]['native'])
        for value in revised.values():
            value['version']=value['version'].replace('-1.fc44','-2.fc44')
            value['source']=value['source'].replace('-1.fc44','-2.fc44')
        (self.root/'bundle.json').write_text(json.dumps(dict(schema=1,variants=entries)))
        self.assertEqual(self.select(revised),self.root/'variants/fedora44')

if __name__=='__main__':
    unittest.main()
