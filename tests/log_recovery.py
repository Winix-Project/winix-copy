#!/usr/bin/python3
"""Small deterministic storage faults, retained originals, and exact replay.

No personal source files and no copy-speed benchmarks are used. --filesystem
runs inside a private user/mount namespace and also tests a real full tmpfs,
a read-only mount, and replacement of the target volume.
"""
import argparse
import contextlib
import hashlib
import json
import os
from pathlib import Path
import select
import signal
import shutil
import sqlite3
import subprocess
import tempfile
import time

parser = argparse.ArgumentParser()
parser.add_argument('build', type=Path)
parser.add_argument('--filesystem', action='store_true')
parser.add_argument('--watchdog', action='store_true')
parser.add_argument('--report', type=Path)
args = parser.parse_args()
build = args.build.resolve()
results = []


def wait(predicate, timeout=12):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        try:
            value = predicate()
            if value:
                return value
        except (OSError, sqlite3.Error, json.JSONDecodeError):
            pass
        time.sleep(.05)
    raise AssertionError('Condition did not become true within '+str(timeout)+'s')


class Fixture:
    def __init__(self, directory):
        self.root = Path(directory)
        self.logs = self.root/'logs'
        self.logs.mkdir(exist_ok=True)
        self.marker = self.root/'fault'
        self.env = os.environ | {
            'WINIXCOPY_LOG_DIRECTORY': str(self.logs),
            'WINIXCOPY_LOG_RECOVERY_DIRECTORY': str(self.root/'recovery'),
            'WINIXCOPY_LOG_WRITER': str(build/'winix-copy-log-writer'),
            'XDG_CONFIG_HOME': str(self.root/'config'),
            'XDG_STATE_HOME': str(self.root/'state'),
            'WINIXCOPY_TEST_STORAGE_ROOT': str(self.logs),
            'WINIXCOPY_TEST_STORAGE_FAULT': str(self.marker),
            'LD_PRELOAD': str(build/'libwinixcopy-test-storage-fault.so'),
        }
        self.env.pop('WINIXEXPLORER_DESKTOP_CONFIG_HOME', None)
        self.source = subprocess.Popen([str(build/'winixcopy-log-recovery-driver')], env=self.env,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1)
        state = self.reply()
        assert state['ok'], state
        self.database = Path(state['path'])
        self.box = Path(state['box'])
        root_hash = hashlib.sha256(str(self.box.parent).encode()).hexdigest()
        runtime = Path(os.environ.get('XDG_RUNTIME_DIR', '/run/user/'+str(os.getuid())))
        self.runtime = runtime/'winixcopy-log-recovery'/root_hash/self.box.name

    def reply(self):
        assert select.select([self.source.stdout], [], [], 70)[0], 'Publisher reply timeout'
        line = self.source.stdout.readline()
        assert line, ('Publisher exited', self.source.poll())
        return json.loads(line)

    def command(self, command, **values):
        self.source.stdin.write(json.dumps({'command': command} | values)+'\n')
        self.source.stdin.flush()
        return self.reply()

    def events(self, first, count=1, state='Completed'):
        return self.command('events', first=first, count=count, state=state)

    def sql(self, query):
        with sqlite3.connect(self.database, timeout=.2) as db:
            return db.execute(query).fetchall()

    def delivery(self):
        return json.loads((self.runtime/'delivery.json').read_text())

    def recovered(self, count):
        wait(lambda: self.sql('SELECT COUNT(*) FROM results')[0][0] == count)
        wait(lambda: int(self.delivery().get('confirmed_results', '-1')) == count and not self.delivery().get('error'))
        state = self.command('flush')
        assert state['ok'] and int(state['unconfirmed']) == 0, state

    def finish(self, count):
        state = self.command('finish')
        assert self.source.wait(timeout=5) == 0
        wait(lambda: not self.box.exists())
        with sqlite3.connect(self.database) as db:
            assert db.execute('PRAGMA integrity_check').fetchall() == [('ok',)]
            assert db.execute('PRAGMA foreign_key_check').fetchall() == []
            assert db.execute('SELECT complete FROM meta').fetchone() == (1,)
            assert db.execute('SELECT COUNT(*),MIN(seq),MAX(seq) FROM results').fetchone() == (count, 1, count)
            assert db.execute('SELECT COUNT(*) FROM delivery_receipts WHERE applied=0').fetchone() == (0,)
            created, activity = db.execute('SELECT created,last_activity FROM meta').fetchone()
            assert created > 1_000_000_000_000 and activity >= created, (created, activity)
        return state

    def close(self):
        self.marker.unlink(missing_ok=True)
        if self.source.poll() is None:
            self.source.kill()
            self.source.wait(timeout=3)
        # Only test-owned helpers whose command line names this exact fixture.
        candidates = []
        with contextlib.suppress(OSError, ValueError):
            candidates.append(int((self.root/'recovery/service.pid').read_text()))
        with contextlib.suppress(OSError, ValueError, json.JSONDecodeError):
            candidates.append(int(self.delivery()['pid']))
        for pid in candidates:
            with contextlib.suppress(OSError):
                command = Path('/proc', str(pid), 'cmdline').read_bytes()
                if str(self.root).encode() in command and b'winix-copy-log-writer' in command:
                    os.kill(pid, signal.SIGKILL)


def case(name, action, mount=False):
    start = time.monotonic()
    with tempfile.TemporaryDirectory(prefix='winixcopy-recovery-'+name+'-') as temporary:
        root = Path(temporary)
        if mount:
            (root/'logs').mkdir()
            subprocess.run(['mount', '-t', 'tmpfs', '-o', 'size=4M,mode=0700', 'tmpfs', str(root/'logs')], check=True)
        fixture = Fixture(root)
        try:
            action(fixture)
        finally:
            fixture.close()
            if mount:
                subprocess.run(['umount', '-l', str(root/'logs')], check=True)
    record = {'case': name, 'seconds': round(time.monotonic()-start, 3), 'passed': True}
    results.append(record)
    print('PASS '+name, flush=True)


def isolated(f):
    f.events(100)
    assert f.command('flush')['ok']
    f.sql("CREATE TRIGGER injected BEFORE INSERT ON results WHEN CAST(substr(NEW.name,6) AS INTEGER)<55 BEGIN SELECT RAISE(ABORT,'test record constraint'); END")
    f.events(0, 100)
    state = f.command('flush')
    assert not state['ok'] and int(state['unconfirmed']) == 55, state
    assert f.sql('SELECT COUNT(*) FROM results') == [(46,)]
    assert f.sql('SELECT COUNT(*) FROM items') == [(46,)]  # no partial attempts/items
    # Fresh events must still be accepted while earlier results await retry.
    f.events(101, 3)
    f.command('flush')
    wait(lambda: f.sql('SELECT COUNT(*) FROM results') == [(49,)])
    f.sql('DROP TRIGGER injected')
    f.recovered(104)
    f.finish(104)


def dependent(f):
    f.events(0, state='Running')
    assert f.command('flush')['ok']
    f.sql("CREATE TRIGGER injected BEFORE INSERT ON results WHEN NEW.name='file-0' BEGIN SELECT RAISE(ABORT,'first attempt result rejected'); END")
    f.events(0)
    assert not f.command('flush')['ok']
    f.events(0, state='Running')
    f.events(0)
    f.events(1)
    f.command('flush')
    wait(lambda: f.sql('SELECT COUNT(*) FROM results') == [(1,)])
    assert f.sql("SELECT COUNT(*) FROM attempts WHERE item_id=(SELECT id FROM items WHERE name='file-0')") == [(1,)]
    f.sql('DROP TRIGGER injected')
    f.recovered(3)
    assert f.sql("SELECT number,state FROM attempts WHERE item_id=(SELECT id FROM items WHERE name='file-0') ORDER BY number") == [(1, 'Completed'), (2, 'Completed')]
    f.finish(3)


def busy_after_source_exit(f):
    f.events(0)
    assert f.command('flush')['ok']
    lock = sqlite3.connect(f.database)
    lock.execute('BEGIN IMMEDIATE')
    f.events(1, 55)
    state = f.command('flush')
    assert not state['ok'] and int(state['unconfirmed']) == 55, state
    assert f.box.exists()
    f.command('finish')
    assert f.source.wait(timeout=5) == 0
    lock.rollback()
    lock.close()
    wait(lambda: not f.box.exists())
    assert f.sql('SELECT COUNT(*),MIN(seq),MAX(seq) FROM results') == [(56, 1, 56)]
    assert f.sql('SELECT complete FROM meta') == [(1,)]


def storage_error(f, mode):
    f.events(0)
    assert f.command('flush')['ok']
    f.marker.write_text(mode)
    f.events(1, 55)
    state = f.command('flush')
    assert not state['ok'] and int(state['unconfirmed']) == 55, state
    assert len(list(f.box.glob('*.batch'))) >= 2
    f.events(56, 3)
    f.command('flush')
    f.marker.unlink()
    f.recovered(59)
    f.finish(59)


def lost_acknowledgement(f):
    f.events(0)
    assert f.command('flush')['ok']
    f.marker.write_text('after-commit')
    # Fault one result: asynchronous batching may split a larger submission
    # under load, so its first committed batch need not contain every result.
    f.events(1)
    wait(lambda: Path(str(f.marker)+'.entered').exists())
    assert f.sql('SELECT COUNT(*) FROM results') == [(2,)]
    assert int(f.delivery()['confirmed_results']) == 1, 'No delivery acknowledgement was published'
    f.events(2, 11)
    f.recovered(13)
    assert f.sql('SELECT COUNT(*) FROM attempts') == [(13,)]
    f.finish(13)


def publisher_crash(f):
    f.events(0, 8)
    assert f.command('flush')['ok']
    f.source.stdin.write('{"command":"crash"}\n')
    f.source.stdin.flush()
    assert f.source.wait(timeout=3) == 77
    wait(lambda: not f.box.exists())
    assert f.sql('SELECT COUNT(*) FROM results') == [(8,)]
    assert f.sql('SELECT complete FROM meta') == [(0,)]
    assert f.sql('SELECT termination FROM meta') == [('unconfirmed',)]


def runtime_reconstruction(f):
    f.events(0)
    assert f.command('flush')['ok']
    lock = sqlite3.connect(f.database)
    lock.execute('BEGIN IMMEDIATE')
    f.events(1, 55)
    assert not f.command('flush')['ok']
    f.command('finish')
    assert f.source.wait(timeout=5) == 0
    # Model a reboot's lost /run status and a stopped recovery service.
    service = int((f.root/'recovery/service.pid').read_text())
    os.kill(service, signal.SIGKILL)
    with contextlib.suppress(ProcessLookupError):
        os.kill(int(f.delivery()['pid']), signal.SIGKILL)
    shutil.rmtree(f.runtime)
    time.sleep(.1)
    service_process = subprocess.Popen([str(build/'winix-copy-log-writer'), '--recovery-service', str(f.root/'recovery')], env=f.env,
        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        wait(lambda: f.delivery().get('error'))
        published = json.loads((f.runtime/'reconstructed.json').read_text())
        assert int(published['results']) == 56, published
        lock.rollback()
        lock.close()
        wait(lambda: not f.box.exists())
        assert f.sql('SELECT COUNT(*),MIN(seq),MAX(seq) FROM results') == [(56, 1, 56)]
    finally:
        if service_process.poll() is None:
            service_process.terminate()
        service_process.wait(timeout=3)


def damaged_batch(f):
    f.events(0)
    assert f.command('flush')['ok']
    lock = sqlite3.connect(f.database)
    lock.execute('BEGIN IMMEDIATE')
    f.events(1, 7)
    assert not f.command('flush')['ok']
    original = sorted(f.box.glob('*.batch'))[-1]
    payload = original.read_bytes()
    damaged = bytearray(payload)
    damaged[-1] ^= 1
    original.write_bytes(damaged)
    lock.rollback()
    lock.close()
    wait(lambda: 'checksum' in f.delivery().get('error', '').lower())
    assert original.exists() and f.box.exists()
    assert f.sql('SELECT COUNT(*) FROM results') == [(1,)]
    original.write_bytes(payload)  # restore only this generated fixture
    f.recovered(8)
    f.finish(8)


def missing_batch(f):
    f.events(0)
    assert f.command('flush')['ok']
    lock = sqlite3.connect(f.database)
    lock.execute('BEGIN IMMEDIATE')
    f.events(1, 7)
    assert not f.command('flush')['ok']
    original = sorted(f.box.glob('*.batch'))[-1]
    held = original.with_suffix('.held-by-test')
    original.rename(held)
    f.events(8, 4)
    f.command('flush')
    lock.rollback()
    lock.close()
    wait(lambda: 'missing earlier' in f.delivery().get('error', '').lower())
    assert f.sql('SELECT COUNT(*) FROM results') == [(1,)]
    assert f.box.exists() and held.exists()
    held.rename(original)
    f.recovered(12)
    f.finish(12)


def corrupt_database(f):
    f.events(0)
    assert f.command('flush')['ok']
    # Snapshot only this generated fixture, to model storage repair later.
    saved = f.root/'repaired-fixture.sqlite'
    source = sqlite3.connect(f.database)
    repair = sqlite3.connect(saved)
    source.backup(repair)
    source.close()
    repair.close()
    service = int((f.root/'recovery/service.pid').read_text())
    os.kill(service, signal.SIGSTOP)
    pid = int(f.delivery()['pid'])
    os.kill(pid, signal.SIGKILL)
    wait(lambda: not Path('/proc', str(pid)).exists() or Path('/proc', str(pid), 'stat').read_text().split()[2] == 'Z')
    for suffix in ('-wal', '-shm'):
        Path(str(f.database)+suffix).unlink(missing_ok=True)
    f.database.write_bytes(b'Damaged generated database header')
    os.kill(service, signal.SIGCONT)
    f.events(1, 3)
    assert not f.command('flush')['ok']
    wait(lambda: 'not a database' in f.delivery().get('error', '').lower())
    assert f.box.exists() and len(list(f.box.glob('*.batch'))) >= 2
    # The implementation must retain evidence rather than overwrite corruption.
    assert f.database.read_bytes().startswith(b'Damaged generated')
    os.kill(service, signal.SIGSTOP)
    os.replace(saved, f.database)
    os.kill(service, signal.SIGCONT)
    f.recovered(4)
    f.finish(4)


def stalled_worker(f):
    f.events(0)
    assert f.command('flush')['ok']
    frozen = int(f.delivery()['pid'])
    os.kill(frozen, signal.SIGSTOP)
    f.events(1, 7)
    wait(lambda: int(json.loads((f.runtime/'published.json').read_text())['results']) == 8)
    f.events(8, 4)
    wait(lambda: int(json.loads((f.runtime/'published.json').read_text())['results']) == 12)
    state = f.command('status')
    assert int(state['unconfirmed']) == 11 and f.box.exists(), state
    # The publisher can end while the SQL worker is frozen. A stopped process
    # cannot invent a heartbeat; the service must replace it after 60 seconds.
    f.source.stdin.write('{"command":"finish"}\n')
    f.source.stdin.flush()
    f.reply()
    assert f.source.wait(timeout=3) == 0
    assert f.box.exists(), 'Publisher completion must not wait sixty seconds for frozen SQL'
    wait(lambda: not f.box.exists(), timeout=70)
    assert f.sql('SELECT COUNT(*),MIN(seq),MAX(seq) FROM results') == [(12, 1, 12)]
    assert f.sql('SELECT complete FROM meta') == [(1,)]


def real_full(f):
    f.events(0)
    assert f.command('flush')['ok']
    filler = f.logs/'filler'
    with filler.open('wb', buffering=0) as output:
        try:
            while True:
                output.write(b'x'*4096)
        except OSError as error:
            assert error.errno == 28, error
    f.events(1, 55)
    state = f.command('flush')
    assert not state['ok'] and int(state['unconfirmed']) == 55, state
    assert f.sql('SELECT COUNT(*) FROM results') == [(1,)]
    filler.unlink()
    f.recovered(56)
    f.finish(56)


def read_only(f):
    f.events(0)
    assert f.command('flush')['ok']
    # A superblock cannot become read-only with writable descriptors open.
    # Use a read-only bind mount and restart only this generated log's helper.
    service = int((f.root/'recovery/service.pid').read_text())
    os.kill(service, signal.SIGSTOP)
    os.kill(int(f.delivery()['pid']), signal.SIGKILL)
    subprocess.run(['mount', '--bind', str(f.logs), str(f.logs)], check=True)
    subprocess.run(['mount', '-o', 'remount,bind,ro', str(f.logs)], check=True)
    os.kill(service, signal.SIGCONT)
    try:
        f.events(1, 5)
        state = f.command('flush')
        assert not state['ok'] and int(state['unconfirmed']) == 5, state
    finally:
        subprocess.run(['umount', str(f.logs)], check=True)
    f.recovered(6)
    f.finish(6)


def replaced_volume(f):
    f.events(0)
    assert f.command('flush')['ok']
    subprocess.run(['mount', '-t', 'tmpfs', '-o', 'size=1M,mode=0700', 'tmpfs', str(f.logs)], check=True)
    try:
        f.events(1, 5)
        state = f.command('flush')
        assert not state['ok'] and int(state['unconfirmed']) == 5, state
        assert not list(f.logs.iterdir()), 'A replacement volume must stay empty'
    finally:
        subprocess.run(['umount', str(f.logs)], check=True)
    f.recovered(6)
    f.finish(6)


if args.watchdog:
    case('stopped-worker-60-second-watchdog', stalled_worker)
elif args.filesystem:
    case('kernel-ENOSPC', real_full, mount=True)
    case('kernel-read-only', read_only, mount=True)
    case('replacement-volume', replaced_volume, mount=True)
else:
    case('55-isolated-events', isolated)
    case('dependent-attempt-order', dependent)
    case('BUSY-recovery-after-publisher-exit', busy_after_source_exit)
    for mode in ('io', 'full', 'readonly'):
        case('injected-'+mode, lambda fixture, mode=mode: storage_error(fixture, mode))
    case('commit-with-lost-acknowledgement', lost_acknowledgement)
    case('publisher-crash-evidence', publisher_crash)
    case('reboot-runtime-reconstruction', runtime_reconstruction)
    case('damaged-outbox-retained-until-repaired', damaged_batch)
    case('missing-middle-batch-cannot-be-skipped', missing_batch)
    case('corrupt-database-retained-until-repaired', corrupt_database)

report = {'passed': len(results), 'cases': results}
print(json.dumps(report, indent=2), flush=True)
if args.report:
    args.report.write_text(json.dumps(report, indent=2)+'\n')
