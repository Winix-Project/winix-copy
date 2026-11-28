#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Use native dpkg/RPM evaluators for conditional component dependencies."""
import json
import importlib.util
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import capture_bundle
import capture_platform
import package_capture


@unittest.skipUnless(shutil.which('dpkg-checkbuilddeps'), 'APT dependency parser only')
class DependencyGuards(unittest.TestCase):
    def setUp(self):
        if capture_platform.native_identity('kio')['backend'] != 'apt':
            self.skipTest('Native APT libraries required')

    def test_inactive_newer_components_do_not_force_new_dependencies(self):
        native={name:capture_platform.native_identity(name) for name in capture_platform.COMPONENTS}
        self.check(native, inactive=True, expected=0)

    def test_active_component_requirements_are_not_suppressed(self):
        native={name:capture_platform.native_identity(name) for name in capture_platform.COMPONENTS}
        self.check(native, inactive=False, expected=1)

    def check(self,native,inactive,expected):
        with tempfile.TemporaryDirectory(prefix='winixcopy-dependency-test-') as folder:
            root=Path(folder)
            directory=root/'variants/test'
            directory.mkdir(parents=True)
            hashes={}
            for _,_,target in capture_platform.COMPONENTS.values():
                path=directory/('lib'+target+'.so.6')
                path.write_bytes(b'isolated manifest fixture')
                hashes[path.name]=capture_bundle.digest(path)
            compatibility={name:capture_bundle.family(value) for name,value in native.items()}
            if inactive:
                for value in compatibility.values():value['upstream']='99.99.0'
            entry=dict(id='test',directory='variants/test',native=native,compatibility=compatibility,
                       sha256=hashes,capture_code_sha256='test',
                       dependencies={'apt':'libc6, winixcopy-test-missing-runtime-dependency (>= 999)'})
            # A real multi-component package has a common runtime floor and
            # additional dependencies that belong only to individual pairs.
            baseline=dict(entry,id='baseline',compatibility={
                name:dict(value,upstream='0.0.0') for name,value in compatibility.items()},
                dependencies={'apt':'libc6'})
            (root/'bundle.json').write_text(json.dumps(dict(schema=1,variants=[baseline,entry])))
            (root/'debian').mkdir()
            (root/'debian/control').write_text('Source: winixcopy\n\nPackage: winixcopy\nArchitecture: any\nDescription: Isolated dependency test\n')
            requirements=package_capture.dependencies(root,'apt')
            self.assertEqual(requirements.split(', ').count('libc6'),1)
            result=subprocess.run(['dpkg-checkbuilddeps','-I','-d',requirements],
                                  cwd=root,capture_output=True,text=True)
            self.assertEqual(result.returncode,expected,requirements+'\n'+result.stderr)


@unittest.skipUnless(shutil.which('rpmbuild') and importlib.util.find_spec('rpm'), 'Native RPM library/build tools only')
class RpmDependencyGuards(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary=tempfile.TemporaryDirectory(prefix='winixcopy-rpm-dependencies-')
        cls.addClassCleanup(cls.temporary.cleanup)
        cls.root=Path(cls.temporary.name)
        top=cls.root/'rpmbuild'
        for name in ['BUILD','BUILDROOT','RPMS','SOURCES','SPECS','SRPMS']:(top/name).mkdir(parents=True)
        runtime=cls.root/'capture';entries=[]
        for release,requirements in [('42',['wxc-old-a','wxc-old-b']),('44',['wxc-new-a','wxc-new-b'])]:
            directory=runtime/'variants'/('fedora'+release);directory.mkdir(parents=True)
            hashes={}
            for _,_,target in capture_platform.COMPONENTS.values():
                path=directory/('lib'+target+'.so.6');path.write_bytes(b'dependency evaluator fixture')
                hashes[path.name]=capture_bundle.digest(path)
            native={}
            for key in capture_platform.COMPONENTS:
                source='kf6-kio' if key=='kio' else 'kf6-kjobwidgets'
                native[key]=dict(backend='dnf',source=source+'-6.25.0-1.fc'+release+'.src.rpm',
                                 version=source+'-6.25.0-1.fc'+release)
            entries.append(dict(id='fedora'+release,directory='variants/fedora'+release,native=native,
                                compatibility={key:capture_bundle.family(value) for key,value in native.items()},
                                sha256=hashes,capture_code_sha256='fixture',dependencies={'dnf':['wxc-shared',*requirements]}))
        (runtime/'bundle.json').write_text(json.dumps(dict(schema=1,variants=entries)))
        requirements=package_capture.dependencies(runtime,'dnf')
        cls.packages={}
        definitions={
            'native':('Provides: kf6-kio-core-libs(x86-64) = 6.25.0\nProvides: kf6-kjobwidgets(x86-64) = 6.25.0\nProvides: wxc-shared\n'),
            'future':('Provides: kf6-kio-core-libs(x86-64) = 6.99.0\nProvides: kf6-kjobwidgets(x86-64) = 6.99.0\n'),
            'old':('Provides: wxc-old-a\nProvides: wxc-old-b\n'),
            'new':('Provides: wxc-new-a\nProvides: wxc-new-b\n'),
            'subject':''.join('Requires: '+line+'\n' for line in requirements.splitlines()),
        }
        for name,fields in definitions.items():
            spec=top/'SPECS'/(name+'.spec')
            spec.write_text('%global debug_package %{nil}\nName: wxc-test-'+name+'\nVersion: 1\nRelease: 1\n'
                            'Summary: Disposable native dependency evaluator fixture\nLicense: MIT\nBuildArch: noarch\n'+fields+
                            '\n%description\nDisposable dependency test; never installed in the system database.\n'
                            '\n%prep\n:\n%build\n:\n%install\nmkdir -p %{buildroot}\n%files\n')
            result=subprocess.run(['rpmbuild','-bb','--define','_topdir '+str(top),str(spec)],capture_output=True,text=True)
            if result.returncode:raise AssertionError(result.stdout[-3000:]+result.stderr[-3000:])
            cls.packages[name]=next((top/'RPMS/noarch').glob('wxc-test-'+name+'-*.rpm'))

    def evaluate(self,native,abi,expected):
        import rpm
        # Evaluate real RPM requirements using only in-memory fixture providers.
        # The supported dummy backend supplies an empty database without opening
        # or locking the host database. No install transaction is ever run.
        rpm.addMacro('_db_backend','dummy')
        rpm.addMacro('_dbpath',str(self.root/'empty-database'))
        try:
            transaction=rpm.TransactionSet()
            packages=[self.packages[native],*([self.packages[abi]] if abi else []),self.packages['subject']]
            for path in packages:
                with path.open('rb') as stream:header=transaction.hdrFromFdno(stream.fileno())
                transaction.addInstall(header,str(path),'i')
            problems=transaction.check()
            transaction.closeDB()
        finally:
            rpm.delMacro('_dbpath')
            rpm.delMacro('_db_backend')
        self.assertEqual(int(bool(problems)),expected,repr(problems))

    def test_old_sdk_requirements_suffice_without_new_sdk_dependencies(self):self.evaluate('native','old',0)
    def test_new_sdk_requirements_are_an_alternative(self):self.evaluate('native','new',0)
    def test_active_family_without_either_abi_is_rejected(self):self.evaluate('native',None,1)
    def test_inactive_family_does_not_require_either_abi(self):self.evaluate('future',None,0)


if __name__=='__main__':unittest.main()
