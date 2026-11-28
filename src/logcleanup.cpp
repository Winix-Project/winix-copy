// SPDX-License-Identifier: GPL-3.0-or-later
#include "logcleanup.h"
#include "logaccess.h"
#include "operationlog.h"
#include "logoutbox.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QVariant>
#include <cstdio>
#include <cerrno>
namespace WinixCopyLog {
namespace {
struct Descriptor { int fd = -1; ~Descriptor() { if (fd >= 0) ::close(fd); } };
bool regularOwned(const QString &path, bool optional = false) {
    struct stat info;
    if (::lstat(QFile::encodeName(path).constData(), &info) != 0) return optional && errno == ENOENT;
    return S_ISREG(info.st_mode) && info.st_uid == getuid() && info.st_nlink == 1;
}
qint64 timestamp(const QString &path) {
    // This SQL connection exists only inside the disposable helper, never the UI.
    qint64 result = 0;
    const QString connection = "winixcopy-cleanup";
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(path);
        db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=100");
        if (db.open()) {
            QSqlQuery query(db);
            // Match WinixCopy metadata and item schemas, not just a .sqlite suffix.
            if (query.exec("SELECT version,created,active,operation,pid,complete,inventory_complete,count FROM meta WHERE id=1") && query.next()) {
                const int version = query.value(0).toInt();
                const qint64 created = query.value(1).toLongLong();
                const bool recognized = version >= 2 && version <= 8 && created > 0 && !query.value(3).toString().isEmpty();
                query.finish();
                if (recognized && query.exec("SELECT id,source,state,updated FROM items LIMIT 0")) {
                    query.finish();
                    if (version >= 6 && query.exec("SELECT ended,last_activity FROM meta WHERE id=1") && query.next()) {
                        result = query.value(0).toLongLong();
                        if (result <= 0) result = qMax(created, query.value(1).toLongLong());
                    } else {
                        result = created;
                        query.finish();
                        if (query.exec("SELECT MAX(updated) FROM items") && query.next()) result = qMax(result, query.value(0).toLongLong());
                    }
                    // Orphaned/crashed and legacy logs have no reliable end time.
                    // Keep them for at least the retention period after their last disk write.
                    query.finish();
                    QSqlQuery ended(db);
                    bool hasEnd = false;
                    if (version >= 6 && ended.exec("SELECT ended FROM meta WHERE id=1") && ended.next()) hasEnd = ended.value(0).toLongLong() > 0;
                    if (!hasEnd) {
                        result = qMax(result, QFileInfo(path).lastModified().toMSecsSinceEpoch());
                        const QFileInfo wal(path + "-wal");
                        if (wal.exists()) result = qMax(result, wal.lastModified().toMSecsSinceEpoch());
                    }
                }
            }
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    return result;
}
}
QJsonObject cleanupLogs(const Settings &preferences, qint64 now, const QStringList &protectedPaths, bool observeSettings) {
    int deleted = 0, skipped = 0;
    QJsonArray errors;
    const qint64 duration = retentionMilliseconds(preferences);
    if (!preferences.cleanupEnabled || !duration || now <= 0)
        return {{"deleted", 0}, {"skipped", 0}, {"errors", errors}};
    const qint64 cutoff = now - duration;
    static const QRegularExpression name("^\\d{4}-\\d{2}-\\d{2}_\\d{2}-\\d{2}-\\d{2}-\\d{3}_[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\\.sqlite$");
    const QStringList suffixes{"-wal", "-shm", "-journal", ".lease", ".access"};
    auto directories = preferences.directories;
    directories << preferences.directory;
    directories.removeDuplicates();
    QStringList visited;
    for (const auto &folder : directories) {
        const QFileInfo info(folder);
        if (!QDir::isAbsolutePath(folder) || !info.exists()) continue;
        if (!info.isDir() || info.isSymLink() || info.ownerId() != uint(getuid())) { errors.append("Cannot safely clean log folder: " + folder); continue; }
        if (!info.isReadable() || !info.isWritable()) { errors.append("Cannot access log folder: " + folder); continue; }
        const auto canonical = info.canonicalFilePath();
        if (visited.contains(canonical)) continue;
        visited << canonical;
        const QDir dir(canonical);
        for (const auto &file : dir.entryInfoList({"*.sqlite"}, QDir::Files | QDir::System | QDir::NoDotAndDotDot)) {
            const auto path = file.absoluteFilePath();
            if (!name.match(file.fileName()).hasMatch()) continue;
            bool protectedLog = false;
            for (const auto &protectedPath : protectedPaths) {
                if (QFileInfo(protectedPath).canonicalFilePath() == file.canonicalFilePath()) { protectedLog = true; break; }
            }
            if (protectedLog || QFileInfo::exists(Recovery::path(path)+"/manifest.json") || !regularOwned(path)) { ++skipped; continue; }
            bool safe = true;
            for (const auto &suffix : suffixes) safe = safe && regularOwned(path + suffix, true);
            if (!safe) { ++skipped; continue; }
            AccessLock access;
            if (!access.acquire(path, true)) { ++skipped; continue; }
            // Retain the lease lock until all associated files have been removed.
            // Missing legacy leases use the existing Linux writer-lock probe.
            Descriptor lease;
            lease.fd = ::open(QFile::encodeName(path + ".lease").constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
            if ((lease.fd < 0 && errno != ENOENT) || (lease.fd >= 0 && ::flock(lease.fd, LOCK_EX | LOCK_NB) != 0) || (lease.fd < 0 && isRecording(path))) { ++skipped; continue; }
            const qint64 ended = timestamp(path);
            if (ended <= 0 || ended > cutoff) { ++skipped; continue; }
            // Recheck the complete family immediately before deletion. Never
            // remove a foreign file, symbolic link, or file still being written.
            safe = regularOwned(path);
            for (const auto &suffix : suffixes) safe = safe && regularOwned(path + suffix, true);
            if (!safe) { ++skipped; continue; }
            if (observeSettings) {
                const auto current = settings();
                if (!current.cleanupEnabled || current.retentionValue != preferences.retentionValue || current.retentionUnit != preferences.retentionUnit)
                    return {{"deleted", deleted}, {"skipped", skipped}, {"errors", errors}, {"checkedAt", now}};
            }
            if (!QFile::remove(path)) { errors.append("Cannot delete expired log: " + path); continue; }
            ++deleted;
            for (const auto &suffix : suffixes) {
                const auto companion = path + suffix;
                if (QFileInfo::exists(companion) && !QFile::remove(companion)) errors.append("Cannot delete expired log companion: " + companion);
            }
        }
    }
    return {{"deleted", deleted}, {"skipped", skipped}, {"errors", errors}, {"checkedAt", now}};
}
int runCleanup(const QStringList &protectedPaths) {
    const auto result = cleanupLogs(settings(), QDateTime::currentMSecsSinceEpoch(), protectedPaths, true);
    std::puts(QJsonDocument(result).toJson(QJsonDocument::Compact).constData());
    return result["errors"].toArray().isEmpty() ? 0 : 1;
}
}
