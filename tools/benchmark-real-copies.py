#!/usr/bin/env python3
"""The user-mandated WinixCopy real-data logging benchmark; no production settings change."""
import argparse
import datetime
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import sqlite3
import statistics
import subprocess
import sys
import tempfile
import time
from zoneinfo import ZoneInfo


def save(path, value):
    temporary = path.with_suffix(path.suffix + '.tmp')
    temporary.write_text(json.dumps(value, ensure_ascii=False, indent=2) + '\n')
    temporary.replace(path)


def scan(root):
    entries = {}
    stack = [root]
    while stack:
        path = stack.pop()
        info = path.lstat()
        kind = 'link' if path.is_symlink() else 'directory' if path.is_dir() else 'file'
        if kind == 'file' and not path.is_file():
            raise RuntimeError('Unsupported special source: ' + str(path))
        entries[str(path.relative_to(root))] = dict(
            kind=kind, size=info.st_size, mtimeNs=info.st_mtime_ns,
            ctimeNs=info.st_ctime_ns, dev=info.st_dev, ino=info.st_ino,
            mode=info.st_mode,
            **({'target': os.readlink(path)} if kind == 'link' else {}))
        if kind == 'directory':
            with os.scandir(path) as children:
                stack.extend(Path(child.path) for child in children)
    return entries


def system_state():
    cpu = list(map(int, Path('/proc/stat').read_text().splitlines()[0].split()[1:9]))
    return dict(cpu=cpu, loadavg=Path('/proc/loadavg').read_text().strip(),
                memory={line.split(':')[0]: line.split(':')[1].strip()
                        for line in Path('/proc/meminfo').read_text().splitlines()
                        if line.startswith(('MemAvailable:', 'Dirty:', 'Writeback:'))})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qa', type=Path)
    parser.add_argument('--storage-root', type=Path, required=True,
                        help='Storage root containing Disk D/vala and Disk D/MyCloud/MyCloudHelper')
    parser.add_argument('--tests-dir', type=Path, default=Path.home() / 'Downloads/tests')
    parser.add_argument('--iso', type=Path, default=Path.home() / 'Downloads/HBCD_PE_x64.iso')
    parser.add_argument('--runner', type=Path, help='Installed winix-copy-run; defaults to PATH or ~/.local/bin')
    parser.add_argument('--plan', action='store_true', help='Print paths without copying or creating directories')
    parser.add_argument('--inner', action='store_true')
    parser.add_argument('--resume', action='store_true', help='Continue retained completed runs in --qa')
    args = parser.parse_args()
    stamp = datetime.datetime.now(ZoneInfo('Africa/Tunis')).strftime('%Y%m%d-%H%M%S')
    qa = (args.qa or Path(__file__).resolve().parents[1] / 'qa' / ('real-speed-' + stamp)).resolve()
    token = qa.name.removeprefix('real-speed-')
    disk = args.storage_root.expanduser().resolve()
    disk_d = disk / 'Disk D'
    tests = args.tests_dir.expanduser().resolve()
    vala = disk_d / 'vala'
    cloud = disk_d / 'MyCloud/MyCloudHelper'
    iso = args.iso.expanduser().resolve()
    extra = cloud / 'CV New Gen'
    cases = [
        ('1-vala-sibling', vala, disk_d / ('vala - WinixCopy speed ' + token)),
        ('2-vala-to-tests', vala, tests / ('vala - WinixCopy speed ' + token)),
        ('3-cloud-to-tests', cloud, tests / ('MyCloudHelper - WinixCopy speed ' + token)),
        ('4-iso-to-mylinux', iso, disk / ('HBCD_PE_x64 - WinixCopy speed ' + token + '.iso')),
        ('5-small-files-sibling', extra, disk_d / ('CV New Gen - WinixCopy speed ' + token)),
    ]
    runner = (args.runner or Path(shutil.which('winix-copy-run') or Path.home() / '.local/bin/winix-copy-run')).expanduser().resolve()
    if args.plan:
        print(json.dumps({'runner': str(runner), 'qa': str(qa),
                          'cases': [{'case': case, 'source': str(source), 'destination': str(destination)}
                                    for case, source, destination in cases]}, indent=2))
        return 0
    qa.mkdir(mode=0o700, parents=True, exist_ok=True)
    if not args.inner:
        with tempfile.TemporaryDirectory(prefix='winixcopy-real-speed-session-') as temporary:
            env = os.environ.copy()
            for kind in ('CONFIG', 'DATA', 'STATE', 'CACHE', 'RUNTIME'):
                directory = Path(temporary) / kind.lower()
                directory.mkdir(mode=0o700)
                env['XDG_' + kind + ('_DIR' if kind == 'RUNTIME' else '_HOME')] = str(directory)
            for key in list(env):
                if key.startswith(('WINIXCOPY_LOG_', 'WINIXEXPLORER_DESKTOP_')):
                    env.pop(key)
            env.update(QT_QPA_PLATFORM='offscreen', QT_LOGGING_RULES='*.debug=false')
            command = ['dbus-run-session', '--', sys.executable, __file__, '--qa', str(qa), '--inner',
                       '--storage-root', str(disk), '--tests-dir', str(tests), '--iso', str(iso),
                       '--runner', str(runner)]
            if args.resume:
                command.append('--resume')
            return subprocess.run(command, env=env).returncode

    tests.mkdir(exist_ok=True, parents=True)
    for _, source, destination in cases:
        assert source.exists(), 'Required source missing: ' + str(source)
        assert not os.path.lexists(destination), 'Destination already exists: ' + str(destination)
    save(qa / 'owned-destinations.json', [str(destination) for _, _, destination in cases])
    (qa / 'winixcopyrc').write_text('[Logs]\nEnabled=true\nAutoDelete=false\n')
    config = Path(os.environ['XDG_CONFIG_HOME']) / 'winixcopyrc'
    shutil.copyfile(qa / 'winixcopyrc', config)
    results = json.loads((qa / 'runs.json').read_text()) if args.resume else []
    manifests = json.loads((qa / 'source-manifests.json').read_text()) if args.resume else {}
    digests = json.loads((qa / 'source-sha256.json').read_text()) if args.resume else {}
    if not args.resume:
        assert not (qa / 'runs.json').exists(), 'Use --resume for an existing benchmark'
    progress = {'status': 'running', 'stage': 'preparing', 'completedRuns': len(results), 'totalRuns': 20}

    def stage(name, **values):
        if values.get('run', progress.get('run')) != progress.get('run'):
            for field in ('nativeSeconds', 'flushSeconds', 'childPid'):
                progress.pop(field, None)
        if values.get('case', progress.get('case')) != progress.get('case') or name not in ('source-checksums', 'verify-destination'):
            progress.pop('fileBytes', None)
            progress.pop('fileTotal', None)
        progress.update(stage=name, updated=datetime.datetime.now(ZoneInfo('Africa/Tunis')).isoformat(), **values)
        save(qa / 'progress.json', progress)

    def digest(path, label):
        value = hashlib.sha256()
        size, tick = 0, time.monotonic()
        with path.open('rb', buffering=0) as data:
            while chunk := data.read(4 * 1024 * 1024):
                value.update(chunk)
                size += len(chunk)
                if time.monotonic() - tick > 2:
                    stage(label, fileBytes=size, fileTotal=path.stat().st_size)
                    tick = time.monotonic()
        return value.hexdigest()

    def clean(destination, identity):
        assert str(destination) in json.loads((qa / 'owned-destinations.json').read_text())
        info = destination.lstat()
        assert (info.st_dev, info.st_ino) == identity and info.st_uid == os.getuid()
        assert not destination.is_symlink()
        if destination.is_dir():
            shutil.rmtree(destination)
        else:
            destination.unlink()
        fd = os.open(destination.parent, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(fd)
        finally:
            os.close(fd)

    try:
        for case, source, _ in cases:
            stage('source-checksums', case=case)
            if str(source) not in manifests:
                entries = scan(source)
                manifests[str(source)] = entries
                for relative, entry in entries.items():
                    if entry['kind'] == 'file':
                        path = source if relative == '.' else source / relative
                        key = str(path)
                        if key not in digests:
                            digests[key] = digest(path, 'source-checksums')
                assert scan(source) == entries, 'Source changed during initial checksum pass'
        save(qa / 'source-manifests.json', manifests)
        save(qa / 'source-sha256.json', digests)
        for case_number, (case, source, destination) in enumerate(cases):
            expected = manifests[str(source)]
            total_bytes = sum(e['size'] for e in expected.values() if e['kind'] == 'file')
            # AB/BA within each case; alternate the first condition across cases too.
            first = [False, True] if case_number % 2 == 0 else [True, False]
            for position, enabled in enumerate(first + list(reversed(first))):
                run = f'{case}-{position + 1}-' + ('log' if enabled else 'no-log')
                if any(r['case'] == case and r['position'] == position + 1 for r in results):
                    continue
                assert scan(source) == expected, 'Source changed before ' + run
                assert not os.path.lexists(destination)
                required = int(total_bytes * 1.03) + 512 * 1024 * 1024
                assert shutil.disk_usage(destination.parent).free > required, 'Insufficient free space for ' + run
                logs = qa / 'logs' / run
                if logs.exists():
                    logs.rename(logs.with_name(run + '-rejected-' + stamp))
                logs.mkdir(parents=True)
                # Advisory eviction of this source's clean file data only. No global
                # cache drop, remount, I/O limit, scheduler or sysctl changes.
                stage('source-cache-advice', case=case, run=run)
                for relative, entry in expected.items():
                    if entry['kind'] != 'file':
                        continue
                    path = source if relative == '.' else source / relative
                    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW)
                    try:
                        os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED)
                    finally:
                        os.close(fd)
                env = os.environ | {'WINIXCOPY_LOG_ENABLED': str(int(enabled)),
                                    'WINIXCOPY_LOG_DIRECTORY': str(logs),
                                    'WINIXCOPY_LOG_STOP_ON_FAILURE': '0'}
                command = [str(runner), '/usr/bin/kioclient',
                           '--noninteractive', '--platform', 'offscreen', 'copy',
                           source.as_uri(), destination.as_uri()]
                stage('copy', case=case, run=run, runStarted=time.time())
                before = system_state()
                start = time.perf_counter()
                with (qa / (run + '.stdout')).open('wb') as stdout, (qa / (run + '.stderr')).open('wb') as stderr:
                    child = subprocess.Popen(command, env=env, stdout=stdout, stderr=stderr, start_new_session=True)
                    stage('copy', childPid=child.pid)
                    try:
                        while True:
                            pid, status, usage = os.wait4(child.pid, os.WNOHANG)
                            if pid:
                                child.returncode = os.waitstatus_to_exitcode(status)
                                break
                            if time.perf_counter() - start > 3600:
                                raise TimeoutError('Owned benchmark copy exceeded one hour')
                            time.sleep(.05)
                    except BaseException:
                        os.killpg(child.pid, signal.SIGTERM)
                        child.wait(timeout=15)
                        raise
                native_seconds = time.perf_counter() - start
                after = system_state()
                if child.returncode:
                    save(qa / (run + '-native-failure.json'), dict(case=case, logging=enabled,
                         nativeSeconds=native_seconds, exitCode=child.returncode, comparable=False))
                assert child.returncode == 0, f'Native copy failed: {run}; see its stderr'
                identity = destination.lstat()
                identity = (identity.st_dev, identity.st_ino)
                stage('flush', case=case, run=run)
                flush_start = time.perf_counter()
                for relative, entry in expected.items():
                    if entry['kind'] != 'file':
                        continue
                    path = destination if relative == '.' else destination / relative
                    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW)
                    try:
                        os.fsync(fd)
                    finally:
                        os.close(fd)
                directories = [destination if rel == '.' else destination / rel
                               for rel, e in expected.items() if e['kind'] == 'directory']
                for path in sorted(directories, key=lambda p: len(p.parts), reverse=True) + [destination.parent]:
                    fd = os.open(path, os.O_RDONLY | os.O_DIRECTORY)
                    try:
                        os.fsync(fd)
                    finally:
                        os.close(fd)
                flush_seconds = time.perf_counter() - flush_start
                durable_seconds = time.perf_counter() - start
                stage('verify-destination', case=case, run=run)
                actual = scan(destination)
                assert set(actual) == set(expected), 'Missing/extra entries: ' + run
                for relative, wanted in expected.items():
                    got = actual[relative]
                    assert got['kind'] == wanted['kind']
                    if wanted['kind'] == 'file':
                        assert got['size'] == wanted['size']
                    elif wanted['kind'] == 'link':
                        assert got['target'] == wanted['target']
                for relative, entry in expected.items():
                    if entry['kind'] == 'file':
                        src = source if relative == '.' else source / relative
                        dst = destination if relative == '.' else destination / relative
                        assert digest(dst, 'verify-destination') == digests[str(src)], 'Content mismatch: ' + run
                assert scan(source) == expected, 'Source changed during ' + run
                databases = list(logs.glob('*.sqlite'))
                log_report = None
                if enabled:
                    assert len(databases) == 1, 'Expected exactly one actual log'
                    # Native completion may hand off a durable outbox before
                    # SQL has finished. Keep this wait outside copy timings.
                    deadline = time.monotonic() + 65
                    while True:
                        try:
                            with sqlite3.connect(databases[0].as_uri()+'?mode=ro',uri=True,timeout=.2) as pending:
                                ready = pending.execute('SELECT active FROM meta WHERE id=1').fetchone()
                            if ready and not ready[0]:break
                        except sqlite3.Error:
                            pass
                        if time.monotonic() >= deadline:raise RuntimeError('Log delivery did not finish: '+run)
                        time.sleep(.1)
                    with sqlite3.connect(databases[0].as_uri()+'?mode=ro',uri=True) as db:
                        db.row_factory = sqlite3.Row
                        meta = dict(db.execute('SELECT * FROM meta').fetchone())
                        assert meta['version'] == 8
                        numbers = db.execute('SELECT MIN(seq),MAX(seq),COUNT(*) FROM results').fetchone()[:]
                        assert numbers == (1, numbers[2], numbers[2]) or numbers == (None, None, 0)
                        assert not db.execute('PRAGMA foreign_key_check').fetchall()
                        assert db.execute('PRAGMA integrity_check').fetchone()[0] == 'ok'
                        complete = ((meta['active'], meta['complete'], meta['inventory_complete']) == (0, 1, 1)
                                    and meta['count'] == meta['completed'] == meta['result_count'] == len(expected))
                        if complete:
                            assert db.execute('SELECT COUNT(DISTINCT item_id) FROM results').fetchone()[0] == len(expected)
                            assert not db.execute("SELECT 1 FROM results WHERE state NOT IN ('Completed','Ready')").fetchall()
                        log_report = dict(inventory=meta['count'], results=meta['result_count'],
                                          complete=complete, expectedResults=len(expected), meta=meta,
                                          bytes=sum(p.stat().st_size for p in logs.iterdir() if p.is_file()), path=str(databases[0]))
                else:
                    assert not databases, 'Logging-off run unexpectedly created a database'
                delta = [a - b for a, b in zip(after['cpu'], before['cpu'])]
                cpu_busy = 100 * (sum(delta) - delta[3] - delta[4]) / max(1, sum(delta))
                result = dict(case=case, repetition=position // 2 + 1, position=position + 1,
                              logging=enabled, bytes=total_bytes, stopOnLogFailure=False,
                              files=sum(e['kind'] == 'file' for e in expected.values()),
                              directories=sum(e['kind'] == 'directory' for e in expected.values()),
                              nativeSeconds=native_seconds, flushSeconds=flush_seconds,
                              nativeAndFlushSeconds=durable_seconds,
                              userSeconds=usage.ru_utime, systemSeconds=usage.ru_stime,
                              processPeakRssKiB=usage.ru_maxrss, inputBlocks=usage.ru_inblock,
                              outputBlocks=usage.ru_oublock, systemCpuBusyPercent=cpu_busy,
                              systemBefore=before, systemAfter=after,
                              sha256Verified=True, sourceUnchanged=True, log=log_report)
                results.append(result)
                save(qa / 'runs.json', results)
                stage('cleanup', case=case, run=run)
                clean(destination, identity)
                progress['completedRuns'] = len(results)
                stage('run-complete', nativeSeconds=native_seconds, flushSeconds=flush_seconds)
                print(json.dumps({'case': case, 'logging': enabled, 'nativeSeconds': native_seconds,
                                  'flushSeconds': flush_seconds, 'completed': len(results)}, ensure_ascii=False), flush=True)
        summaries = []
        for case, source, destination in cases:
            selected = [r for r in results if r['case'] == case]
            groups = {str(enabled): [r for r in selected if r['logging'] == enabled] for enabled in (False, True)}
            off, on = (statistics.median(r['nativeSeconds'] for r in groups[str(e)]) for e in (False, True))
            full_logs = sum(bool(r['log'].get('complete', True)) for r in groups['True'])
            summaries.append(dict(case=case, source=str(source), destination=str(destination),
                                  files=selected[0]['files'], bytes=selected[0]['bytes'],
                                  withoutLogSeconds=off, withLogSeconds=on,
                                  nativeOverheadPercent=(on / off - 1) * 100 if full_logs == 2 else None,
                                  fullLogOverheadComparable=full_logs == 2,
                                  withoutLogFlushSeconds=statistics.median(r['nativeAndFlushSeconds'] for r in groups['False']),
                                  withLogFlushSeconds=statistics.median(r['nativeAndFlushSeconds'] for r in groups['True']),
                                  completeLogRuns=full_logs,
                                  runs=selected))
        outcome = 'completed_with_log_failures' if any(c['completeLogRuns'] != 2 for c in summaries) else 'passed'
        save(qa / 'summary.json', {'status': outcome, 'runs': len(results), 'cases': summaries})
        assert all(not os.path.lexists(destination) for _, _, destination in cases)
        stage('complete', status=outcome, completedRuns=len(results), copiesRemoved=True)
        return 0
    except BaseException as error:
        stage('failed', status='failed', error=repr(error))
        raise


if __name__ == '__main__':
    raise SystemExit(main())
