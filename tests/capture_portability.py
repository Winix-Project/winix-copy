#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check both package backends and refusal to mix native source ABIs."""
import json
import subprocess
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))
from capture_platform import native_identity, verify_capture


class CapturePortability(unittest.TestCase):
    def test_apt_native_sources_include_distribution_patches(self):
        with patch('capture_platform.shutil.which', return_value='/usr/bin/dpkg-query'), patch(
            'capture_platform.output', return_value='libkf6kiocore6:amd64\tkf6-kio\t6.12.0-0ubuntu2'
        ):
            native = native_identity('kio')
            self.assertEqual(native['source'], 'kf6-kio')
            self.assertEqual(native['version'], '6.12.0-0ubuntu2')

    def test_rpm_original_and_newer_sources_need_no_release_list(self):
        for version in ('6.7.0-1.fc41', '6.18.0-1.fc41', '6.99.0-1.fc99'):
            with self.subTest(version=version), patch('capture_platform.shutil.which', side_effect=[None, '/usr/bin/rpm']), patch(
                'capture_platform.output', return_value='kf6-kjobwidgets-' + version + '.src.rpm'
            ):
                self.assertEqual(native_identity('jobwidgets')['source'], 'kf6-kjobwidgets-' + version + '.src.rpm')

    def test_rpm_transaction_with_two_versions_defers_adapter_selection(self):
        with patch('capture_platform.shutil.which', side_effect=[None, '/usr/bin/rpm']), patch(
            'capture_platform.output', return_value='kf6-kio-6.7.0-1.fc41.src.rpm\nkf6-kio-6.18.0-1.fc41.src.rpm'
        ):
            with self.assertRaisesRegex(RuntimeError, 'transaction in progress'):
                native_identity('kio')

    def test_foreign_dpkg_tool_does_not_hide_native_rpm_libraries(self):
        with patch('capture_platform.shutil.which', return_value='/usr/bin/tool'), patch(
            'capture_platform.output', side_effect=[subprocess.CalledProcessError(1, ['dpkg-query']),
                                                   'kf6-kio-6.18.0-1.fc41.src.rpm']
        ):
            native = native_identity('kio')
            self.assertEqual(native['backend'], 'dnf')
            self.assertEqual(native['source'], 'kf6-kio-6.18.0-1.fc41.src.rpm')

    def test_matching_pair_runs_and_updated_native_package_requires_rebuild(self):
        with tempfile.TemporaryDirectory() as folder:
            directory = Path(folder)
            natives = {}
            for component, target in [('kio', 'KF6KIOCore'), ('jobwidgets', 'KF6JobWidgets')]:
                native = dict(backend='dnf', package=component, source=component + '.src.rpm', version='6.7.0-1.fc41', target=target)
                natives[component] = native
                library = directory / f'lib{target}.so.6'
                library.write_bytes(b'fixture')
                library.with_name(library.name + '.json').write_text(json.dumps(dict(schema=1, native=native)))
            with patch('capture_platform.native_identity', side_effect=lambda c: natives[c]):
                verify_capture(directory)
            changed = dict(natives['kio'], version='6.18.0-1.fc41')
            with patch('capture_platform.native_identity', side_effect=lambda c: changed if c == 'kio' else natives[c]):
                with self.assertRaisesRegex(RuntimeError, 'changed since this adapter was built'):
                    verify_capture(directory)
            (directory / 'libKF6JobWidgets.so.6.json').write_text('{broken')
            with patch('capture_platform.native_identity', side_effect=lambda c: natives[c]):
                with self.assertRaises(ValueError):
                    verify_capture(directory)


if __name__ == '__main__':
    unittest.main()
