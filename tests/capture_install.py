#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Verify the installed launcher/writer produces every file outcome."""
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import time

prefix = Path(sys.argv[1]).resolve()
launcher = prefix / 'bin/winix-copy-run'
with tempfile.TemporaryDirectory(prefix='winixcopy-installed-') as folder:
    root = Path(folder)
    env = os.environ | dict(QT_QPA_PLATFORM='offscreen', WINIXCOPY_LOG_DIRECTORY=str(root / 'logs'))
    env.pop('WINIXCOPY_LOG_WRITER', None)
    for kind in ('CONFIG','STATE','DATA','CACHE','RUNTIME'):
        path=root/kind.lower()
        path.mkdir(mode=0o700)
        env['XDG_'+kind+('_DIR' if kind=='RUNTIME' else '_HOME')]=str(path)
    source=root/'source'
    source.mkdir()
    for number in range(37):
        (source/f'{number:03d}_ملف.txt').write_text(str(number))
    result=subprocess.run([str(launcher),'kioclient','--noninteractive','copy',str(source),str(root/'destination')],
                          env=env,capture_output=True,text=True,timeout=40)
    assert result.returncode==0,result.stderr
    deadline=time.monotonic()+15
    while True:
        databases=list((root/'logs').glob('*.sqlite'))
        if len(databases)==1:
            with sqlite3.connect(databases[0]) as db:
                try: meta=db.execute('SELECT complete,active,count,completed FROM meta').fetchone()
                except sqlite3.OperationalError: meta=None
                if meta==(1,0,38,38):
                    assert db.execute("SELECT COUNT(*),COUNT(DISTINCT source) FROM items WHERE kind!='Directory'").fetchone()==(37,37)
                    assert db.execute('PRAGMA integrity_check').fetchone()==('ok',)
                    break
        assert time.monotonic()<deadline,('incomplete installed capture',result.stderr)
        time.sleep(.1)
    assert sorted(p.read_text() for p in (root/'destination').iterdir())==sorted(str(i) for i in range(37))
    print('PASS installed launcher, writer and complete pair: 37 unique files, exact inventory and content')
    status=json.loads((root/'state/winixcopy/capture-status.json').read_text())
    assert status['state']=='ready' and status['mode']=='prebuilt',status
    assert not (root/'cache/winixcopy/capture').exists()
    assert not (root/'config/systemd/user/winixcopy-capture.timer').exists()
    assert not (prefix/'share/winixcopy/capture-sdk').exists()
    catalogs=sorted({*prefix.glob('lib*/winixcopy/capture/bundle.json'),
                     *prefix.glob('lib/*/winixcopy/capture/bundle.json')})
    if catalogs:
        assert len(catalogs)==1,catalogs
        catalog=json.loads(catalogs[0].read_text())
        assert any(Path(status['directory'])==(catalogs[0].parent/item['directory']) for item in catalog['variants'])
        print('PASS selected an installed catalog component; no source SDK, build cache or compilation timer')
    else:
        print('PASS explicitly built developer pair; no automatic compiler or maintenance timer')
