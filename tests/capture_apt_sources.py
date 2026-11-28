#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Preserve authenticated source settings for native APT repository formats."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))
import capture_apt_sources as sources


class SourceRepositories(unittest.TestCase):
    def test_debian_cloud_mirror(self):
        policy = ('libkf6kiocore6:\n *** 6.13.0-6 500\n'
                  '        500 mirror+file:/etc/apt/mirrors/debian.list trixie/main amd64 Packages\n'
                  '        100 /var/lib/dpkg/status\n')
        with patch.object(sources.subprocess, 'check_output', side_effect=['6.13.0-6', policy]):
            repository = sources.native_repository('libkf6kiocore6:amd64')
        self.assertEqual(repository, ('mirror+file:/etc/apt/mirrors/debian.list', 'trixie', 'main'))
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / 'sources.list.d').mkdir()
            (root / 'sources.list.d/debian.sources').write_text(
                'Types: deb deb-src\nURIs: mirror+file:///etc/apt/mirrors/debian.list\n'
                'Suites: trixie trixie-updates\nComponents: main\n'
                'Signed-By: /usr/share/keyrings/debian-archive-keyring.gpg\n')
            entry = sources.source_entry(*repository, sources=root)
            self.assertIn('Types: deb-src\n', entry)
            self.assertIn('URIs: mirror+file:///etc/apt/mirrors/debian.list\n', entry)
            self.assertIn('Suites: trixie\n', entry)
            self.assertIn('Signed-By: /usr/share/keyrings/debian-archive-keyring.gpg\n', entry)

    def test_legacy_signed_repository(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / 'sources.list').write_text(
                'deb [signed-by=/keyring.gpg] https://archive.ubuntu.com/ubuntu/ plucky main universe\n')
            entry = sources.source_entry('https://archive.ubuntu.com/ubuntu', 'plucky', 'universe', sources=root)
            self.assertIn('Signed-By: /keyring.gpg\n', entry)
            self.assertIn('Components: universe\n', entry)

    def test_installed_version_without_repository_is_rejected(self):
        policy = ' *** 6.13.0-6 100\n        100 /var/lib/dpkg/status\n'
        with patch.object(sources.subprocess, 'check_output', side_effect=['6.13.0-6', policy]):
            with self.assertRaises(RuntimeError):
                sources.native_repository('libkf6kiocore6:amd64')


if __name__ == '__main__':
    unittest.main()
