#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build logging adapters from the installed distribution's authenticated sources.

One patch set, no release catalogue. Native distribution patches are applied by
its own source tooling. No system libraries or repository settings are changed.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

from capture_platform import COMPONENTS, native_identity
from capture_apt_sources import apt_command

ROOT = Path(__file__).resolve().parent.parent


def run(command, cwd=None):
    subprocess.run([str(x) for x in command], cwd=cwd, check=True)


def replace_once(path, before, after):
    text = path.read_text()
    if text.count(before) != 1:
        raise RuntimeError(f'Unsupported source layout in {path}: expected one {before!r}')
    path.write_text(text.replace(before, after, 1))


def acquire(native, work, source_package=None):
    cache = work / 'sources'
    cache.mkdir(parents=True, exist_ok=True)
    source = work / 'source'
    if native['backend'] == 'apt':
        if source_package is not None:
            # Reproduce an exported maintainer build without another download.
            # dpkg-source additionally verifies the descriptor/archive checksums.
            text = source_package.read_text()
            source_name = re.search(r'^Source: (.+)$', text, re.M)
            version = re.search(r'^Version: (.+)$', text, re.M)
            if not source_name or not version or source_name[1] != native['source'] or version[1] != native['version']:
                raise RuntimeError('Supplied DSC does not match the installed native source identity')
            archives = re.findall(r'^ ([0-9a-f]{64}) +(\d+) +([^\n]+)$', text, re.M)
            if not archives:
                raise RuntimeError('Native DSC has no SHA-256 source checksums')
            for expected, size, name in archives:
                if Path(name).name != name:
                    raise RuntimeError('Invalid source archive filename')
                archive = source_package.parent / name
                with archive.open('rb') as file:
                    actual = hashlib.file_digest(file, 'sha256').hexdigest()
                if archive.stat().st_size != int(size) or actual != expected:
                    raise RuntimeError('Native source archive integrity failure: ' + name)
                shutil.copy2(archive, cache / name)
            shutil.copy2(source_package, cache / source_package.name)
        else:
            # APT authenticates source indices and every downloaded archive.
            run([*apt_command(native, work), 'source', '--download-only', '--only-source',
                 f"{native['source']}={native['version']}"], cache)
        dscs = list(cache.glob('*.dsc'))
        if len(dscs) != 1:
            raise RuntimeError('Expected exactly one authenticated native source descriptor')
        run(['dpkg-source', '-x', dscs[0], source])
    else:
        # DNF5 automatically enables the source counterpart of the binary repo.
        spec = native['source'][:-8]
        if source_package is not None:
            recorded = subprocess.check_output(['rpm', '-qp', '--qf', '%{NAME}-%{VERSION}-%{RELEASE}.src.rpm', source_package], text=True)
            if recorded != native['source']:
                raise RuntimeError('Supplied source RPM does not match the installed native package')
            shutil.copy2(source_package, cache / native['source'])
        else:
            run(['dnf', 'download', '--srpm', '--destdir', cache, spec])
        srpm = cache / native['source']
        if not srpm.is_file():
            raise RuntimeError(f'Native source package not available: {srpm.name}')
        run(['rpmkeys', '--checksig', srpm])
        top = work / 'rpm'
        for folder in ('SOURCES', 'SPECS', 'BUILD', 'BUILDROOT', 'RPMS', 'SRPMS'):
            (top / folder).mkdir(parents=True, exist_ok=True)
        run(['rpm', '-i', '--nodeps', '--define', f'_topdir {top}', srpm])
        specs = list((top / 'SPECS').glob('*.spec'))
        if len(specs) != 1:
            raise RuntimeError('Expected one native RPM spec')
        run(['rpmbuild', '-bp', '--nodeps', '--define', f'_topdir {top}', specs[0]])
        candidates = [p.parent for p in (top / 'BUILD').rglob('CMakeLists.txt')
                      if (p.parent / 'src').is_dir() and
                      re.search(r'project\(\s*(KIO|KJobWidgets)\b', p.read_text(), re.I)]
        if len(candidates) != 1:
            raise RuntimeError(f'Expected one prepared native source tree, found {candidates}')
        source.symlink_to(candidates[0], target_is_directory=True)
    return source


def patch_sources(component, source):
    names = (['kio-copyjob.patch', 'kio-operations.patch'] if component == 'kio'
             else ['kjobwidgets-log-binding.patch'])
    for name in names:
        run(['patch', '--batch', '--fuzz=0', '-p1', '-i', ROOT / 'integrations/kio' / name], source)
    if component == 'kio':
        deletion = source / 'src/core/deletejob.cpp'
        replace_once(deletion, '    QUrl m_currentURL;\n', '    WinixCopyLog::Capture *m_winixcopyLog = nullptr;\n    QUrl m_currentURL;\n')
        for signature, outcome in [
            ('void DeleteJobPrivate::rmFileResult(bool result, bool isLink)', 'false'),
            ('void DeleteJobPrivate::rmdirResult(bool result)', 'true, true'),
        ]:
            marker = signature + '\n{\n    if (result) {\n'
            replace_once(deletion, marker, marker + '        if (m_winixcopyLog) m_winixcopyLog->completed(m_currentURL, {}, ' + outcome + ');\n')
        marker = '        d->m_incomingMetaData = dynamic_cast<KIO::Job *>(job)->metaData();\n'
        report = ('        if (d->m_winixcopyLog) {\n'
                  '            if (job->error()) d->m_winixcopyLog->sourceError(d->m_currentURL, job->errorString(), job->error());\n'
                  '            else d->m_winixcopyLog->completed(d->m_currentURL, {}, false);\n'
                  '        }\n')
        replace_once(deletion, marker, marker + report)
        marker = '    case DELETEJOB_STATE_DELETING_DIRS:\n        if (job->error()) {'
        replace_once(deletion, marker, '    case DELETEJOB_STATE_DELETING_DIRS:\n' + report.replace('{}, false);', '{}, true, true);') + '        if (job->error()) {')
        replace_once(source / 'src/core/restorejob.cpp', '#include "restorejob.h"\n', '#include "restorejob.h"\n#include "capture.h"\n')
        batch = source / 'src/core/batchrenamejob.cpp'
        replace_once(batch, '    QList<QUrl> m_srcList;', '    WinixCopyLog::Capture *m_winixcopyLog = nullptr;\n    QList<QUrl> m_srcList;')
        text = batch.read_text()
        moves = list(re.finditer(r'^([ \t]+)KIO::Job \*job = KIO::moveAs\(oldUrl, m_newUrl, KIO::HideProgressInfo\);$', text, re.M))
        if len(moves) != 1:
            raise RuntimeError('Unsupported native batch rename dispatch')
        move = moves[0]
        indent = move[1]
        injection = indent + 'if (m_winixcopyLog) m_winixcopyLog->start(oldUrl, m_newUrl, {}, -1);\n' + indent + 'WinixCopyLog::Capture::Suppress suppress;\n'
        text = text[:move.start()] + injection + text[move.start():]
        # Native no-op renames have no child job/result; record their explicit skip.
        unchanged = '    if (m_newUrl == m_oldUrl) {'
        if unchanged in text:
            text = text.replace(unchanged, unchanged + '\n        if (m_winixcopyLog) m_winixcopyLog->skipped(oldUrl, false, QStringLiteral("Name unchanged; native rename skipped this item"));', 1)
        batch.write_text(text)
        # This callback changed internally between Frameworks releases. Locate
        # the same operation by its function and preserve its native body.
        path = source / 'src/core/copyjob.cpp'
        text = path.read_text()
        # Preserve native list names, batched skip accounting and the newer
        # finishWithError path. Attach to each decision, before its native body.
        for marker, directory in [
            ('        if (shouldSkip(dir)) {\n', 'true'),
            ('        if (!bCopyFile) {\n', 'false'),
            ('        // Move on the next file\n', 'false'),
        ]:
            if text.count(marker) != 1:
                raise RuntimeError('Unsupported native copy skip decision')
            indent = '            ' if 'if (' in marker else '        '
            text = text.replace(marker, marker + indent + 'if (m_winixcopyLog) m_winixcopyLog->skipped(it->uSource, ' + directory + ');\n', 1)
        begin = text.index('void CopyJobPrivate::slotResultCopyingFiles(KJob *job)\n{')
        end = text.index('\nvoid ', begin + 5)
        body = text[begin:end]
        marker = '                    if (!KIO::delegateExtension<AskUserActionInterface *>(q)) {\n'
        if body.count(marker) != 2:
            raise RuntimeError('Unsupported native copy error decisions')
        body = body.replace(marker, marker + '                        if (m_winixcopyLog) m_winixcopyLog->sourceError((*it).uSource, job->errorString(), job->error());\n')
        text = text[:begin] + body + text[end:]
        # The concrete native return type changed from SimpleJob to MkdirJob.
        # Attach to the mkdir operation and preserve its type/ownership setup.
        dispatch = re.compile(r'^([ \t]+)KIO::\w+ \*newjob = KIO::mkdir\(it->uDest, -1\);$', re.M)
        matches = list(dispatch.finditer(text))
        if len(matches) != 1:
            raise RuntimeError('Unsupported native directory creation dispatch')
        match = matches[0]
        text = text[:match.start()] + match[1] + 'if (m_winixcopyLog) m_winixcopyLog->start(it->uSource, it->uDest, QStringLiteral("Directory"), 0);\n' + text[match.start():]
        path.write_text(text)
        start = 'void CopyJobPrivate::slotStart()\n{\n    Q_Q(CopyJob);\n    if (q->isSuspended()) {\n        return;\n    }\n'
        replace_once(path, start, start + '    if (m_winixcopyLog) {\n        if (!m_winixcopyLog->prepare(m_srcList, m_globalDest, m_asMethod, [this] { slotStart(); }, {{QStringLiteral("defaultPermissions"), m_defaultPermissions}, {QStringLiteral("autoRenameFiles"), m_bAutoRenameFiles}, {QStringLiteral("autoRenameDirs"), m_bAutoRenameDirs}, {QStringLiteral("autoSkipFiles"), m_bAutoSkipFiles}, {QStringLiteral("autoSkipDirs"), m_bAutoSkipDirs}, {QStringLiteral("overwriteAllFiles"), m_bOverwriteAllFiles}, {QStringLiteral("overwriteAllDirs"), m_bOverwriteAllDirs}, {QStringLiteral("overwriteWhenOlder"), m_bOverwriteWhenOlder}})) return;\n        if (!m_winixcopyLog->healthy() && qEnvironmentVariableIntValue("WINIXCOPY_LOG_STOP_ON_FAILURE")) {\n            q->setError(ERR_CANNOT_WRITE);\n            q->setErrorText(QStringLiteral("WinixCopy could not create a complete file log."));\n            q->emitResult();\n            return;\n        }\n    }\n')
        replace_once(path, '    QTimer *m_reportTimer;', '    QTimer *m_reportTimer;\n    WinixCopyLog::Capture *m_winixcopyLog = nullptr;')
        text = path.read_text()
        begin = text.index('void CopyJobPrivate::slotResultDeletingDirs(KJob *job)\n{')
        end = text.index('\nvoid ', begin + 5)
        body = text[begin:end]
        if body.count('if (job->error()) {') != 1 or body.count('} else {') != 1:
            raise RuntimeError('Unsupported directory-cleanup callback; no partial adapter will be built')
        body = body.replace('if (job->error()) {', 'if (job->error()) {\n        if (m_winixcopyLog) m_winixcopyLog->cleanupError(static_cast<KIO::SimpleJob *>(job)->url(), job->errorString(), job->error());', 1)
        body = body.replace('} else {', '} else {\n        if (m_winixcopyLog) m_winixcopyLog->cleanupDone(static_cast<KIO::SimpleJob *>(job)->url());', 1)
        path.write_text(text[:begin] + body + text[end:])
        cmake = source / 'src/core/CMakeLists.txt'
        sources = [ROOT / 'src' / n for n in ('configfile.cpp', 'operationlog.cpp', 'logoutbox.cpp', 'logsettings.cpp')]
        sources.append(ROOT / 'integrations/kio/capture.cpp')
        files = ' '.join('"' + str(p) + '"' for p in sources)
        with cmake.open('a') as f:
            f.write(f'\ntarget_compile_features(KF6KIOCore PRIVATE cxx_std_20)\n'
                    f'target_sources(KF6KIOCore PRIVATE {files})\n'
                    f'target_include_directories(KF6KIOCore PRIVATE "{ROOT}/src" "{ROOT}/integrations/kio")\n'
                    f'set_source_files_properties({files} PROPERTIES COMPILE_OPTIONS "-UQT_NO_CAST_FROM_ASCII;-UQT_NO_CAST_TO_ASCII;-UQT_NO_CAST_FROM_BYTEARRAY;-UQT_NO_URL_CAST_FROM_STRING")\n')
        path = source / 'src/CMakeLists.txt'
        text = path.read_text().replace('\n    add_subdirectory(schemehandlers)\n', '\n    if(NOT KIOCORE_ONLY)\n        add_subdirectory(schemehandlers)\n    endif()\n')
        path.write_text(text)
        path = source / 'CMakeLists.txt'
        text = path.read_text().replace('if (Qt6Gui_VERSION VERSION_GREATER_EQUAL "6.10.0")',
                                       'if (NOT KIOCORE_ONLY AND Qt6Gui_VERSION VERSION_GREATER_EQUAL "6.10.0")')
        path.write_text(text)
    else:
        tracker = source / 'src/kuiserverv2jobtracker.cpp'
        text = tracker.read_text()
        # Snapshot binding metadata after native tracking validation. Both the
        # old map and the newer TrackedJob vector use this hints snapshot.
        hints = list(re.finditer(r'^[ \t]+QVariantMap hints = [^\n]+;\n', text, re.M))
        if len(hints) != 1:
            raise RuntimeError('Unsupported native JobView hints snapshot')
        position = hints[0].end()
        capture = ('    const bool hasWinixCopyLog = job->property("winixcopyLogPath").isValid();\n'
                   '    const QString winixcopyLogPath = job->property("winixcopyLogPath").toString();\n'
                   '    const QString winixcopyLogError = job->property("winixcopyLogError").toString();\n'
                   '    const QString winixcopyServerOwner = hasWinixCopyLog\n'
                   '        ? QDBusConnection::sessionBus().interface()->serviceOwner(QStringLiteral("org.kde.JobViewServer")).value() : QString();\n')
        text = text[:position] + capture + text[position:]
        callbacks = list(re.finditer(r'\[this, watcher, [^\]\n]+\] \{', text))
        if len(callbacks) != 1:
            raise RuntimeError('Unsupported native JobView completion callback')
        match = callbacks[0]
        replacement = match[0][:-3] + ', hasWinixCopyLog, winixcopyLogPath, winixcopyLogError, winixcopyServerOwner] {'
        tracker.write_text(text[:match.start()] + replacement + text[match.end():])
        marker = '        const QString viewObjectPath = reply.value().path();\n'
        binding = ('        if (hasWinixCopyLog && !winixcopyServerOwner.isEmpty()) {\n'
                   '            auto binding = QDBusMessage::createMethodCall(QStringLiteral("org.winix.Copy"), QStringLiteral("/WinixCopy"),\n'
                   '                QStringLiteral("org.winix.Copy1"), QStringLiteral("BindLog"));\n'
                   '            binding << winixcopyServerOwner << viewObjectPath << winixcopyLogPath << winixcopyLogError;\n'
                   '            QDBusConnection::sessionBus().asyncCall(binding, 1000);\n'
                   '        }\n')
        replace_once(tracker, marker, marker + binding)
        replace_once(source / 'src/kdialogjobuidelegate.cpp', '#include <private/qtx11extras_p.h>', '#include <KUserTimestamp>')
        replace_once(source / 'src/kdialogjobuidelegate.cpp', 'QX11Info::appUserTime()', 'KUserTimestamp::userTimestamp()')
        path = source / 'src/kdialogjobuidelegate.cpp'
        path.write_text(path.read_text().replace('__has_include(<private/qtx11extras_p.h>)', '__has_include(<KUserTimestamp>)'))
        replace_once(source / 'src/CMakeLists.txt', 'Qt6::GuiPrivate) # qtx11extras_p.h', 'KF6::WindowSystem) # public user timestamp API')
        path = source / 'CMakeLists.txt'
        text = re.sub(r'if \(Qt6Gui_VERSION VERSION_GREATER_EQUAL "6.10.0"\)\n.*?endif\(\)\n', '', path.read_text(), flags=re.S)
        text = text.replace('Build with support for QX11Info::appUserTime()', 'Build with X11 user timestamp support')
        # find_package must precede add_subdirectory(src), where linking is declared.
        text = text.replace('add_subdirectory(src)', 'find_package(KF6WindowSystem ${KF_DEP_VERSION} REQUIRED)\n\nadd_subdirectory(src)', 1)
        path.write_text(text)


def configure_flags(component, prefix_path):
    flags = ['-DCMAKE_BUILD_TYPE=Release', '-DBUILD_TESTING=OFF', '-DBUILD_QCH=OFF',
             '-DCMAKE_SKIP_RPATH=ON', f'-DCMAKE_PREFIX_PATH={prefix_path}']
    if component == 'kio':
        native = native_identity(component)
        if native['backend'] == 'apt':
            records = subprocess.check_output(['dpkg-query', '-S', '*/kf6/kioworker'], text=True)
            paths = [line.split(': ', 1)[1] for line in records.splitlines()]
        else:
            paths = subprocess.check_output(['rpm', '-qal'], text=True).splitlines()
        workers = {str(Path(path).parent) for path in paths
                   if path.endswith('/kf6/kioworker') and os.access(path, os.X_OK)}
        if len(workers) != 1:
            raise RuntimeError(f'Expected one installed native KIO worker directory, found {workers}')
        flags += ['-DKIOCORE_ONLY=ON', '-DBUILD_DESIGNERPLUGIN=OFF',
                  '-DCMAKE_DISABLE_FIND_PACKAGE_KF6DocTools=TRUE',
                  '-DKDE_INSTALL_LIBEXECDIR=' + str(Path(workers.pop()).parent)]
    if component == 'jobwidgets':
        flags += ['-DBUILD_PYTHON_BINDINGS=OFF']
    return flags


def main(component):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--prefix-path', default=os.environ.get('CMAKE_PREFIX_PATH', ''))
    default = ROOT / 'build-log-capture'
    if component == 'jobwidgets':
        default /= 'jobwidgets'
    parser.add_argument('--build-root', type=Path, default=default)
    parser.add_argument('--jobs', default='2')
    parser.add_argument('--source-package', type=Path, help='Matching native DSC (with archives) or signed source RPM for maintainer rebuilds')
    parser.add_argument('--print-library', action='store_true')
    args = parser.parse_args()
    work = args.build_root.resolve()
    if args.print_library:
        print(json.loads((work / 'artifact.json').read_text())['library'])
        return
    native = native_identity(component)
    names = ['kio-copyjob.patch', 'kio-operations.patch', 'kjobwidgets-log-binding.patch']
    inputs = [Path(__file__), ROOT / 'tools/capture_platform.py', ROOT / 'cmake/WinixCopyDependencies.cmake']
    inputs += [ROOT / 'integrations/kio' / n for n in names]
    inputs += [ROOT / 'integrations/kio' / n for n in ['capture.cpp', 'capture.h']]
    inputs += [ROOT / 'src' / n for n in ['configfile.cpp', 'configfile.h', 'operationlog.cpp',
        'operationlog.h', 'logoutbox.cpp', 'logoutbox.h', 'logsettings.cpp', 'logsettings.h', 'logprotocol.h']]
    digest = hashlib.sha256(json.dumps(native, sort_keys=True).encode() + b''.join(p.read_bytes() for p in inputs)).hexdigest()
    generation = work / ('native-' + digest[:20])
    generation.mkdir(parents=True, exist_ok=True)
    ownership = generation / '.winixcopy-generated'
    ready = generation / 'ready.json'
    if not ready.exists() and (generation / 'source').exists() and ownership.is_file() and ownership.read_text() == digest:
        # Retry only our own interrupted/failed source preparation.
        shutil.rmtree(generation)
        generation.mkdir()
    if not (generation / 'source').exists():
        ownership.write_text(digest)
    if not ready.exists():
        if (generation / 'source').exists():
            raise RuntimeError(f'Incomplete generated source at {generation}; inspect it before retrying in a fresh --build-root')
        source = acquire(native, generation, args.source_package)
        baseline = (ROOT / 'cmake/WinixCopyDependencies.cmake').read_text()
        minimum = re.search(r'WINIXCOPY_KF_MIN_VERSION\s+([\d.]+)', baseline).group(1)
        version = re.search(r'set\(KF_VERSION\s+"([\d.]+)"', (source / 'CMakeLists.txt').read_text()).group(1)
        if tuple(map(int, version.split('.'))) < tuple(map(int, minimum.split('.'))):
            raise RuntimeError(f'KDE Frameworks {minimum} or newer is required')
        patch_sources(component, source)
        ready.write_text(json.dumps(native, indent=2) + '\n')
    source = generation / 'source'
    build = generation / 'build'
    flags = configure_flags(component, args.prefix_path)
    run(['cmake', '-S', source, '-B', build, *flags])
    run(['cmake', '--build', build, '--target', native['target'], '--parallel', args.jobs])
    libraries = list(build.rglob(f"lib{native['target']}.so.6"))
    if len(libraries) != 1:
        raise RuntimeError(f'Expected one built library, found {libraries}')
    library = libraries[0]
    manifest = dict(schema=1, native=native, patch_sha256=digest)
    library.with_name(library.name + '.json').write_text(json.dumps(manifest, indent=2) + '\n')
    work.mkdir(parents=True, exist_ok=True)
    (work / 'artifact.json').write_text(json.dumps(dict(library=str(library)), indent=2) + '\n')
    print('Native logging adapter:', library)


if __name__ == '__main__':
    import sys
    try:
        main(sys.argv.pop(1))
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        raise SystemExit(f'Capture build stopped: {error}')
