#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Opt-in native KIO edge cases using only disposable generated fixtures.

No originals or real mount settings are changed. Noninteractive cases check
native file-operation results, not the appearance of KDE's interactive dialogs.
"""
import argparse
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import stat
import subprocess
import tempfile
import time
from zoneinfo import ZoneInfo

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--external-root',type=Path,required=True)
args=p.parse_args()
if os.getuid()==0:raise SystemExit('Run as the desktop user, not root')
project=Path(__file__).resolve().parent.parent
external=args.external_root.resolve(strict=True)
if not external.is_dir() or external.stat().st_dev==project.stat().st_dev:
    raise SystemExit('A writable directory on another mounted filesystem is required')
output=project/'qa/expanded'/('edges-'+datetime.now(ZoneInfo('Africa/Tunis')).strftime('%Y%m%d-%H%M%S'))
output.mkdir(parents=True)
report={'cases':[],'only_generated_fixtures':True,'external_root':str(external),
        'notes':['Noninteractive native KIO results; interactive conflict dialog appearance is not exercised.',
                 'No real filesystem is filled, unmounted or disconnected. ENOSPC/removal are not covered here.']}

def digest(path):
    h=hashlib.sha256()
    with path.open('rb') as stream:
        for b in iter(lambda:stream.read(1024*1024),b''):h.update(b)
    return h.hexdigest()

def inventory(root):
    tree={}
    for parent,dirs,files in os.walk(root,followlinks=False):
        for name in dirs+files:
            path=Path(parent)/name;s=path.lstat();rel=str(path.relative_to(root))
            if stat.S_ISLNK(s.st_mode):tree[rel]={'link':os.readlink(path)}
            elif stat.S_ISDIR(s.st_mode):tree[rel]={'directory':True}
            elif stat.S_ISREG(s.st_mode):tree[rel]={'size':s.st_size,'sha256':digest(path)}
            else:raise AssertionError('Unexpected fixture file type')
    return tree

def run_case(name,verb,source,destination,success=True,overwrite=False):
    command=['kioclient','--noninteractive']
    if overwrite:command.append('--overwrite')
    command += [verb,source.as_uri(),destination.as_uri()]
    env=os.environ.copy();env['QT_QPA_PLATFORM']='offscreen'
    start=time.monotonic()
    with (output/(name+'.log')).open('w') as log:
        result=subprocess.run(command,stdout=log,stderr=log,env=env,timeout=120)
    row={'name':name,'exit_code':result.returncode,'seconds':round(time.monotonic()-start,3),'expected_success':success}
    report['cases'].append(row)
    if (result.returncode==0)!=success:raise AssertionError(name+': unexpected native KIO result')
    return row

roots=[]
try:
    with tempfile.TemporaryDirectory(prefix='.winixcopy-edges-',dir=project/'qa') as home_name, \
         tempfile.TemporaryDirectory(prefix='.winixcopy-edges-',dir=external) as external_name:
        home=Path(home_name);away=Path(external_name);roots=[home,away]
        source=home/'مصدر ملفات';source.mkdir()
        (source/'مجلد فارغ').mkdir()
        for number in range(1200):
            folder=source/f'group {number%40:02d}';folder.mkdir(exist_ok=True)
            (folder/f'ملف {number:04d}.bin').write_bytes(hashlib.sha256(str(number).encode()).digest()*256)
        (source/'large.bin').write_bytes(b'WinixCopy generated fixture\n'*(1024*256))
        (source/'relative link').symlink_to('group 00/ملف 0000.bin')
        (source/'broken link').symlink_to('absent target')
        expected=inventory(source)
        parent=home/'copy parent';parent.mkdir()
        row=run_case('unicode-tree-links-empty-dirs','copy',source,parent)
        assert inventory(parent/source.name)==expected
        row['all_content_and_structure_verified']=True
        inode=source.stat().st_ino;renamed=home/'renamed fixture'
        row=run_case('same-filesystem-move','move',source,renamed)
        assert not source.exists() and renamed.stat().st_ino==inode and inventory(renamed)==expected
        row['native_rename_inode_preserved']=True
        row=run_case('cross-filesystem-move-out','move',renamed,away)
        moved=away/renamed.name
        assert not renamed.exists() and inventory(moved)==expected
        row['all_content_and_structure_verified']=True
        restored=home/'returned fixture'
        row=run_case('cross-filesystem-move-back','move',moved,restored)
        assert not moved.exists() and inventory(restored)==expected
        row['all_content_and_structure_verified']=True
        original=home/'conflict source.txt';original.write_bytes(b'new fixture contents')
        existing=home/'conflict target.txt';existing.write_bytes(b'old fixture contents')
        row=run_case('conflict-without-overwrite','copy',original,existing,False)
        assert existing.read_bytes()==b'old fixture contents' and original.read_bytes()==b'new fixture contents'
        row['existing_destination_preserved']=True
        row=run_case('explicit-overwrite','copy',original,existing,overwrite=True)
        assert existing.read_bytes()==original.read_bytes()
        row['content_verified']=True
        locked=home/'unwritable';locked.mkdir();locked.chmod(0o500)
        try:
            row=run_case('permission-denied','copy',original,locked,False)
            assert not list(locked.iterdir());row['no_destination_written']=True
        finally:locked.chmod(0o700)
        row=run_case('missing-source','copy',home/'does not exist',home/'missing result',False)
        assert not (home/'missing result').exists();row['no_destination_written']=True
        row=run_case('non-directory-destination-parent','copy',original,existing/'child',False)
        assert existing.read_bytes()==original.read_bytes();row['existing_destination_preserved']=True
        report.update(passed=True,fixture_regular_files=1201,fixture_links=2,fixture_entries=len(expected))
finally:
    report['temporary_destinations_deleted']=all(not root.exists() for root in roots)
    (output/'report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n')
    print(str(output/'report.json'),flush=True)
