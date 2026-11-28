#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify an installed binary package on a clean, compiler-free runtime."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('package',type=Path)
p.add_argument('receipt',type=Path)
p.add_argument('--prefix',type=Path,default=Path('/usr'))
a=p.parse_args()
compilers=['cc','gcc','g++','c++','clang','clang++','cmake','make','ninja','rustc','cargo','rpmbuild']
present={name:shutil.which(name) for name in compilers if shutil.which(name)}
assert not present,('Clean runtime contains developer tools',present)
roots=sorted({*a.prefix.glob('lib*/winixcopy/capture/bundle.json'),
              *a.prefix.glob('lib/*/winixcopy/capture/bundle.json')})
assert len(roots)==1,roots
root=roots[0].parent
catalog=json.loads(roots[0].read_text())
assert catalog['schema']==1 and catalog['variants']
assert not (a.prefix/'share/winixcopy/capture-sdk').exists()
assert not (a.prefix/'lib/systemd/user/winixcopy-capture.timer').exists()
sys.path.insert(0,str(root))
from capture_bundle import checked_directory
from capture_maintenance import selected,status_path
for entry in catalog['variants']:
    checked_directory(root,entry)

if a.package.suffix=='.deb':
    dependencies=subprocess.check_output(['dpkg-deb','-f',str(a.package),'Depends'],text=True)
    files=subprocess.check_output(['dpkg-query','-L','winix-copy'],text=True).splitlines()
    audit=subprocess.check_output(['dpkg','-V','winix-copy'],text=True)
    installed_dependencies=subprocess.check_output(['dpkg-query','-W','-f=${Depends}','winix-copy'],text=True)
    assert ' '.join(installed_dependencies.split())==' '.join(dependencies.split()),'Installed control metadata differs from the candidate'
    control=subprocess.check_output(['dpkg-deb','--ctrl-tarfile',str(a.package)])
    with tarfile.open(fileobj=io.BytesIO(control)) as archive:
        for name in ['md5sums','postinst','prerm','postrm']:
            member=next((item for item in archive.getmembers() if item.name.removeprefix('./')==name),None)
            if member:
                expected=archive.extractfile(member).read()
                actual=subprocess.check_output(['dpkg-query','--control-show','winix-copy',name])
                assert actual==expected,('Installed candidate control mismatch',name)
    assert not any(name in dependencies for name in ['build-essential','cmake','dpkg-dev','-dev'])
else:
    dependencies=subprocess.check_output(['rpm','-qp','--requires',str(a.package)],text=True)
    files=subprocess.check_output(['rpm','-ql','winix-copy'],text=True).splitlines()
    audit=subprocess.check_output(['rpm','-V','winix-copy'],text=True)
    expected=subprocess.check_output(['rpm','-qp','--qf','%{SHA256HEADER}',str(a.package)],text=True)
    actual=subprocess.check_output(['rpm','-q','--qf','%{SHA256HEADER}','winix-copy'],text=True)
    assert len(expected)==64 and actual==expected,'Installed RPM header differs from the candidate'
    assert not any(name in dependencies for name in ['gcc-c++','cmake(','-devel','rpm-build'])
assert not audit.strip(),audit
for path in files:
    assert not any(name in path for name in ['/capture-sdk/','/capture_build.py','/build-log-capture',
                                             '/build-job-binding','winixcopy-capture.timer','winixcopy-capture.service']),path

with tempfile.TemporaryDirectory(prefix='winix-copy-runtime-check-') as folder:
    temp=Path(folder)
    for key in ['CONFIG','DATA','STATE','CACHE']:
        os.environ['XDG_'+key+'_HOME']=str(temp/key.lower())
    os.environ.pop('WINIXEXPLORER_DESKTOP_STATE_HOME',None)
    directory=selected(a.prefix,root)
    assert directory is not None,json.loads(status_path().read_text())
    status=json.loads(status_path().read_text())
    assert status['state']=='ready' and status['mode']=='prebuilt',status
    assert not (temp/'cache/winixcopy/capture').exists()
    assert not (temp/'config/systemd/user').exists()
    entry=next(value for value in catalog['variants'] if root/value['directory']==directory)
    print('SELECTED',entry['id'],entry['compatibility'],flush=True)
    subprocess.run(['dbus-run-session','--',sys.executable,str(Path(__file__).with_name('capture_install.py')),str(a.prefix)],check=True)
    result=dict(package=str(a.package.resolve()),package_sha256=hashlib.sha256(a.package.read_bytes()).hexdigest(),
                selected=entry['id'],compatibility=entry['compatibility'],runtime_mode='prebuilt',
                native_build_tools_present=present,installed_payload_verified=True,
                complete_unicode_copy_log=True,variant_count=len(catalog['variants']))
    a.receipt.parent.mkdir(parents=True,exist_ok=True)
    a.receipt.write_text(json.dumps(result,indent=2)+'\n')
print('PASS clean binary runtime, complete native logs, no compiler/source SDK/compilation timer')
