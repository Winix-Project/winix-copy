#!/usr/bin/python3
"""Real settings CLI, live fallback progress and a persistent native KIO source."""
import configparser
import dbus
import dbus.service
import json
import os
from pathlib import Path
import select
import sqlite3
import subprocess
import sys
import tempfile
import time

if '--inner' not in sys.argv:
    with tempfile.TemporaryDirectory(prefix='winixcopy-settings-') as temporary:
        env = os.environ.copy()
        for kind in ['CONFIG', 'DATA', 'CACHE', 'STATE', 'RUNTIME']:
            path = Path(temporary)/kind.lower(); path.mkdir(mode=0o700)
            env['XDG_'+kind+('_DIR' if kind == 'RUNTIME' else '_HOME')] = str(path)
        env.update(QT_QPA_PLATFORM='offscreen', QT_QUICK_BACKEND='software', XDG_DATA_DIRS='/usr/local/share:/usr/share')
        env['WINIXCOPY_LOG_DIRECTORY'] = str(Path(temporary)/'original logs')
        env['WINIXEXPLORER_DESKTOP_CONFIG_HOME'] = env['XDG_CONFIG_HOME']
        env['WINIXCOPY_LOG_ENABLED'] = '1'
        raise SystemExit(subprocess.run(['dbus-run-session', '--', sys.executable, __file__, *sys.argv[1:], '--inner'], env=env, timeout=110).returncode)

build = Path(sys.argv[1]).resolve(); core = Path(sys.argv[2]).resolve(); widgets = Path(sys.argv[3]).resolve()
root = Path(os.environ['XDG_STATE_HOME']); original = Path(os.environ['WINIXCOPY_LOG_DIRECTORY']); new = root/'new logs العربية'
config = Path(os.environ['XDG_CONFIG_HOME'])/'winixcopyrc'
config.write_text('[Integration]\nEnabled=true\n[Logs]\nAutoDelete=false\n')
bus = dbus.SessionBus()
bridge = dbus.service.BusName('org.winix.CopyPlasmaBridge', bus)
server = dbus.service.BusName('org.kde.JobViewServer', bus)
processes = []
log = (root/'processes.log').open('w')
def check(value, label):
    assert value, label
    print('PASS '+label, flush=True)
def wait(fn, seconds=15):
    end = time.monotonic()+seconds
    while time.monotonic()<end:
        try:
            value = fn()
            if value: return value
        except dbus.DBusException: pass
        time.sleep(.04)
    raise AssertionError('Timed out: '+str(fn))
def api(): return dbus.Interface(bus.get_object('org.winix.Copy', '/WinixCopy'), 'org.winix.Copy1')
def status(): return json.loads(api().Status())
def start():
    proc = subprocess.Popen([build/'winix-copy', '--background'], stdout=log, stderr=log); processes.append(proc)
    wait(lambda: bus.name_has_owner('org.winix.Copy') and api().Ping() == 1)
    return proc

def configure(enabled=True, directory=None, automatic=False, days=14, unit=None):
    value = dict(enabled=enabled, directory=str(directory or original), autoDelete=automatic, retentionDays=days)
    if unit is not None:
        del value['retentionDays']
        value.update(retentionValue=days, retentionUnit=unit)
    result = subprocess.run([build/'winix-copy', '--configure-logs', json.dumps(value), '--background'], capture_output=True, text=True, timeout=15)
    check(result.returncode == 0, 'settings CLI saved '+json.dumps(value))

def native(label):
    destination = root/label
    driver.stdin.write(json.dumps(dict(source=str(source), destination=str(destination)))+'\n'); driver.stdin.flush()
    check(bool(select.select([driver.stdout], [], [], 20)[0]), 'native source responded')
    result = json.loads(driver.stdout.readline())
    check(result['error'] == 0 and destination.read_bytes() == source.read_bytes(), 'native copy contents '+label)
    return result

def snapshot(token, stopped=False):
    value = dict(summary='Copying', state='stopped' if stopped else 'running', percentage=100 if stopped else 30,
                 processedBytes=100 if stopped else 30, totalBytes=100, totalFiles=1, processedFiles=1,
                 value1='/source/example', value2='/destination/example', suspendable=True, killable=True, error=0)
    check(api().Update(token, json.dumps(value)), 'fallback snapshot '+token)
    return next(job for job in status()['jobs'] if job['token'] == token)

def expire(path):
    with sqlite3.connect(path) as db:
        db.execute('UPDATE meta SET ended=?', (int(time.time()*1000)-15*86400000,))
try:
    viewer = start()
    for unit in ['days', 'hours', 'minutes']:
        for amount in [1, 90, 36500]:
            configure(days=amount, unit=unit)
            parsed = configparser.ConfigParser(); parsed.read(config)
            check(parsed.getint('Logs', 'RetentionValue') == amount and parsed.get('Logs', 'RetentionUnit') == unit,
                  'live CLI preserves separate value and unit')
    valid = dict(enabled=True, directory=str(original), autoDelete=False, retentionValue=2, retentionUnit='minutes')
    invalid = [dict(valid, retentionValue=v) for v in [0, -1, 36501, 1.5, 1e100, '2', True, None, [], {}]]
    invalid += [dict(valid, retentionUnit=u) for u in ['', 'seconds', 'Days', 1, None]]
    invalid += [{k:v for k,v in valid.items() if k != missing} for missing in ['retentionValue', 'retentionUnit']]
    invalid += [dict(valid, retentionDays=2)]
    before = config.read_bytes()
    for candidate in invalid:
        check(not api().ConfigureLogs(json.dumps(candidate)), 'invalid live duration rejected: '+json.dumps(candidate))
        check(config.read_bytes() == before, 'invalid duration preserves saved configuration')
    configure()
    parsed = configparser.ConfigParser(); parsed.read(config)
    check(parsed.getint('Logs','RetentionValue') == 14 and parsed.get('Logs','RetentionUnit') == 'days', 'legacy CLI explicitly restores a duration in days')
    env = os.environ.copy(); env['LD_LIBRARY_PATH'] = str(core)+':'+str(widgets)
    # The existing source process uses a separate application profile, just as
    # WinixExplorer does, while reading the shared desktop configuration.
    env['XDG_CONFIG_HOME'] = str(root/'private-profile')
    driver = subprocess.Popen([build/'winixcopy-capture-driver', '--settings-session'], env=env,
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=log, text=True)
    processes.append(driver)
    source = root/'input العربية.txt'; source.write_bytes(b'WinixCopy settings\n'*1024)
    first = native('one'); check(first['hasLogger'] and Path(first['log']).parent == original, 'enabled capture uses original folder')
    configure(False, new)
    second = native('two'); check(not second['hasLogger'] and not second['log'] and not list(new.glob('*.sqlite')), 'disabled capture creates no logger, database or inventory')
    configure(True, new)
    third = native('three'); check(third['hasLogger'] and Path(third['log']).parent == new, 'reenabled capture uses chosen folder')
    check(first['pid'] == second['pid'] == third['pid'], 'settings changes reach the same running native process')
    with sqlite3.connect(third['log']) as db:
        check(db.execute('SELECT count,completed,version,ended FROM meta').fetchone()[:3] == (1,1,8), 'native log retains per-file evidence and schema 8')
        check(db.execute('SELECT ended FROM meta').fetchone()[0] > 0, 'end time persisted')
    configure(True, original)
    running = snapshot('fixture:1001'); running_path = running['logPath']
    configure(False, new)
    completed = snapshot('fixture:1001', True)
    check(completed['logPath'] == running_path, 'running fallback finishes its original log after disable/path change')
    disabled = snapshot('fixture:1002')
    check(disabled.get('logDisabled') and not disabled.get('logPath'), 'disabled fallback creates no log and still presents progress')
    configure(True, new)
    check(snapshot('fixture:1002', True).get('logDisabled'), 'reenabling does not create a partial log for an existing operation')
    current = snapshot('fixture:1003')
    check(Path(current['logPath']).parent == new, 'new fallback uses updated preferences')
    # A late exact source binding remains valid after the folder changes.
    check(api().BindLog(bus.get_unique_name(), '/org/kde/notificationmanager/jobs/JobView_1003', first['log'], ''), 'late exact binding accepts a retained previous log directory')
    check(not api().ConfigureLogs('{"enabled":"false"}'), 'invalid configuration rejected')
    expire(first['log']); expire(third['log'])
    configure(True, new, automatic=False)
    time.sleep(.15)
    check(Path(first['log']).exists() and Path(third['log']).exists(), 'disabled automatic cleanup preserves expired logs')
    configure(False, new, automatic=True)
    wait(lambda: not Path(third['log']).exists())
    check(Path(first['log']).exists(), 'cleanup protects a displayed completed log')
    check(not Path(third['log']).exists(), 'internal cleanup removes expired logs while recording is disabled')
    check(api().SetEnabled(False), 'clear fixture cards'); check(api().SetEnabled(True), 'restore progress integration')
    viewer.terminate(); viewer.wait(5); wait(lambda: not bus.name_has_owner('org.winix.Copy'))
    viewer = start(); wait(lambda: not Path(first['log']).exists())
    check(not Path(first['log']).exists(), 'startup cleanup resumes after the viewer was closed')
    configure(True, new, automatic=False, days=90, unit='minutes')
    viewer.terminate(); viewer.wait(5); wait(lambda: not bus.name_has_owner('org.winix.Copy'))
    viewer = start()
    parsed = configparser.ConfigParser(); parsed.read(config)
    check(parsed.getboolean('Logs', 'Enabled') and not parsed.getboolean('Logs', 'AutoDelete')
          and parsed.getint('Logs','RetentionValue') == 90 and parsed.get('Logs','RetentionUnit') == 'minutes', 'value and unit persist across viewer restarts')
    configured_at = int(time.time()*1000)
    configure(True, new, automatic=True, days=1, unit='minutes')
    wait(lambda: status().get('cleanup', {}).get('checkedAt', 0) >= configured_at)
    periodic = native('periodic-cleanup')
    with sqlite3.connect(periodic['log']) as db:
        db.execute('UPDATE meta SET ended=?', (int(time.time()*1000)-60000,))
    wait(lambda: not Path(periodic['log']).exists(), seconds=70)
    check(not Path(periodic['log']).exists(), 'minute timer removes an expired native fixture without another settings change or restart')
    # Exercise the stopped-viewer CLI path with the new contract as well.
    viewer.terminate(); viewer.wait(5); wait(lambda: not bus.name_has_owner('org.winix.Copy'))
    configure(True, new, automatic=False, days=2, unit='hours')
    check(not bus.name_has_owner('org.winix.Copy'), 'stopped-viewer configuration does not start a persistent viewer')
    parsed = configparser.ConfigParser(); parsed.read(config)
    check(parsed.getint('Logs','RetentionValue') == 2 and parsed.get('Logs','RetentionUnit') == 'hours', 'stopped-viewer CLI preserves the unit')
finally:
    for proc in reversed(processes):
        if proc.poll() is None: proc.terminate()
    for proc in reversed(processes):
        try: proc.wait(5)
        except subprocess.TimeoutExpired: proc.kill(); proc.wait()
    log.close()
    if sys.exc_info()[0]: print((root/'processes.log').read_text()[-8000:])
