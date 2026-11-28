// SPDX-License-Identifier: GPL-3.0-or-later
#include "logsettings.h"
#include "logcleanup.h"
#include "operationlog.h"
#include "logreader.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
using namespace WinixCopyLog;
class LogSettingsTest : public QObject {
    Q_OBJECT
    QTemporaryDir root;
    static constexpr qint64 day = 86400000;
    static constexpr qint64 epoch = 1900000000000;
    QString logs() const { return root.path() + "/logs"; }
    void age(const QString &path, qint64 ended, bool orphan = false, bool legacy = false) {
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", "age"); db.setDatabaseName(path); QVERIFY(db.open());
            QSqlQuery q(db); q.prepare("UPDATE meta SET created=?,ended=?,last_activity=?,active=?,version=?");
            q.addBindValue(ended - 100 * day); q.addBindValue(orphan ? 0 : ended); q.addBindValue(ended); q.addBindValue(orphan ? 1 : 0); q.addBindValue(legacy ? 5 : 6); QVERIFY(q.exec());
        }
        QSqlDatabase::removeDatabase("age");
        QFile f(path); QVERIFY(f.open(QIODevice::ReadWrite)); QVERIFY(f.setFileTime(QDateTime::fromMSecsSinceEpoch(ended), QFileDevice::FileModificationTime));
    }
    QString record(qint64 ended = epoch, bool orphan = false, bool legacy = false) {
        QString path;
        { Writer w("Copy"); path = w.path(); if (!w.error().isEmpty()) return {}; w.item("file:///a", "file:///b", "File", 1, "Completed"); w.finish(0, {}); }
        age(path, ended, orphan, legacy); return path;
    }
    int clean(qint64 now, const QStringList &protectedPaths = {}) { return cleanupLogs(settings(), now, protectedPaths)["deleted"].toInt(); }
private Q_SLOTS:
    void init() {
        QVERIFY(root.isValid());
        QDir(root.path()).removeRecursively(); QVERIFY(QDir().mkpath(root.path()));
        qputenv("WINIXCOPY_LOG_RECOVERY_DIRECTORY",(root.path()+"/recovery").toUtf8());
        qputenv("XDG_CONFIG_HOME", (root.path()+"/config").toUtf8());
        qputenv("WINIXEXPLORER_DESKTOP_CONFIG_HOME", (root.path()+"/config").toUtf8());
        qputenv("WINIXCOPY_LOG_DIRECTORY", logs().toUtf8()); qputenv("WINIXCOPY_LOG_ENABLED", "1");
    }
    void defaultsAndPersistence() {
        auto value = settings(); QVERIFY(value.enabled); QVERIFY(value.cleanupEnabled); QCOMPARE(value.retentionValue, 14); QCOMPARE(value.directory, logs());
        QSettings ini(configPath(), QSettings::IniFormat); ini.setValue("Integration/Enabled", true); ini.setValue("Window/Test", 123); ini.sync();
        value.enabled = false; value.cleanupEnabled = false; value.retentionValue = 30; value.directory = root.path()+"/new logs العربية";
        QString error; QVERIFY2(saveSettings(value, &error), qPrintable(error));
        const auto stored = settings(); QVERIFY(!stored.enabled); QVERIFY(!stored.cleanupEnabled); QCOMPARE(stored.retentionValue, 30); QCOMPARE(stored.directory, value.directory);
        QVERIFY(stored.directories.contains(logs())); QVERIFY(stored.directories.contains(value.directory));
        ini.sync(); QCOMPARE(ini.value("Window/Test").toInt(), 123); QVERIFY(ini.value("Integration/Enabled").toBool());
    }
    void invalidSettingsPreserveSavedValues() {
        auto value = settings(); QVERIFY(saveSettings(value));
        for (const auto days : {0, -1, 36501}) { value.retentionValue = days; QVERIFY(!saveSettings(value)); QCOMPARE(settings().retentionValue, 14); }
        value = settings(); value.directory = "relative"; QVERIFY(!saveSettings(value)); QCOMPARE(settings().directory, logs());
        QFile file(root.path()+"/file"); QVERIFY(file.open(QIODevice::WriteOnly)); file.close(); value.directory = file.fileName(); QVERIFY(!saveSettings(value)); QCOMPARE(settings().directory, logs());
    }
    void unitExpiry_data() {
        QTest::addColumn<QString>("unit"); QTest::addColumn<int>("amount"); QTest::addColumn<qint64>("duration");
        const QList<QPair<QString, qint64>> units{{"days", day}, {"hours", 3600000}, {"minutes", 60000}};
        for (const auto &[unit, scale] : units)
            for (int amount : {1, 2, 59, 60, 1440, 36500})
                QTest::newRow(qPrintable(unit+QString::number(amount))) << unit << amount << amount*scale;
    }
    void unitExpiry() {
        QFETCH(QString, unit); QFETCH(int, amount); QFETCH(qint64, duration);
        auto value = settings(); value.retentionValue = amount; value.retentionUnit = unit;
        QVERIFY(saveSettings(value)); QCOMPARE(settings().retentionValue, amount); QCOMPARE(settings().retentionUnit, unit);
        QCOMPARE(retentionMilliseconds(settings()), duration);
        const auto path = record(); QVERIFY(!path.isEmpty());
        QCOMPARE(clean(epoch-1), 0); QCOMPARE(clean(epoch+duration-1), 0); QVERIFY(QFileInfo::exists(path));
        QCOMPARE(clean(epoch+duration), 1); QVERIFY(!QFileInfo::exists(path));
        for (const auto &suffix : {".lease", ".access", "-wal", "-shm", "-journal"}) QVERIFY(!QFileInfo::exists(path+suffix));
        const auto overdue = record(); QVERIFY(!overdue.isEmpty());
        QCOMPARE(clean(epoch+duration+1), 1); QVERIFY(!QFileInfo::exists(overdue));
    }
    void legacyMigrationAndConservativeFallback() {
        QSettings ini(configPath(), QSettings::IniFormat);
        ini.setValue("Logs/RetentionDays", 30); ini.sync();
        auto value = settings(); QCOMPARE(value.retentionValue, 30); QCOMPARE(value.retentionUnit, QString("days"));
        QVERIFY(saveSettings(value)); ini.sync(); QCOMPARE(ini.value("Logs/RetentionValue").toInt(), 30);
        value.retentionValue = 90; value.retentionUnit = "minutes"; QVERIFY(saveSettings(value));
        ini.sync(); QCOMPARE(ini.value("Logs/RetentionDays").toInt(), 1);
        QCOMPARE(settings().retentionValue, 90); QCOMPARE(settings().retentionUnit, QString("minutes"));
        for (const auto &bad : QList<QVariant>{0, -1, 36501, true, 1.5, "", "abc", "1.5", "999999999999999999999999"}) {
            ini.setValue("Logs/RetentionValue", bad); ini.sync();
            QCOMPARE(settings().retentionValue, 14); QCOMPARE(settings().retentionUnit, QString("days"));
        }
        ini.setValue("Logs/RetentionValue", 2);
        for (const auto &bad : {"", "seconds", "Days"}) {
            ini.setValue("Logs/RetentionUnit", bad); ini.sync();
            QCOMPARE(settings().retentionValue, 14); QCOMPARE(settings().retentionUnit, QString("days"));
        }
        ini.remove("Logs/RetentionValue"); ini.setValue("Logs/RetentionUnit", "minutes"); ini.sync();
        QCOMPARE(settings().retentionValue, 14); QCOMPARE(settings().retentionUnit, QString("days"));
    }
    void invalidUnitsAndStaleCleanup() {
        auto value = settings(); QVERIFY(saveSettings(value)); const auto path = record();
        for (const auto &bad : {"seconds", "", "Days"}) {
            value.retentionUnit = bad; QVERIFY(!saveSettings(value));
            QCOMPARE(settings().retentionUnit, QString("days"));
            QCOMPARE(cleanupLogs(value, epoch+100*day)["deleted"].toInt(), 0);
        }
        value.retentionValue = 1; value.retentionUnit = "minutes"; QVERIFY(saveSettings(value));
        const auto stale = settings(); value.retentionUnit = "hours"; QVERIFY(saveSettings(value));
        QCOMPARE(cleanupLogs(stale, epoch+60000, {}, true)["deleted"].toInt(), 0);
        QCOMPARE(clean(epoch+60000), 0); QVERIFY(QFileInfo::exists(path));
        value.cleanupEnabled = false; QVERIFY(saveSettings(value)); QCOMPARE(clean(epoch+2*day), 0);
        value.cleanupEnabled = true; value.retentionUnit = "minutes"; QVERIFY(saveSettings(value));
        LogReadDatabase reader; reader.setDatabaseName(path); QVERIFY(reader.open());
        QCOMPARE(clean(epoch+60000), 0); reader.close();
        QCOMPARE(clean(epoch+60000, {path}), 0); QCOMPARE(clean(epoch+60000), 1);
    }
    void disabledStopsWriterAndPreservesRunningOperation() {
        Writer active("Move"); QVERIFY(!active.path().isEmpty()); QVERIFY(isRecording(active.path()));
        auto value = settings(); value.enabled = false; value.directory = root.path()+"/new"; QVERIFY(saveSettings(value));
        Writer disabled("Copy"); QVERIFY(disabled.path().isEmpty()); QVERIFY(disabled.error().isEmpty());
        disabled.item("file:///x", "file:///y", "File", 1, "Completed"); QVERIFY(disabled.flush()); disabled.finish(0, {});
        QVERIFY(QDir(value.directory).entryList(QDir::Files|QDir::NoDotAndDotDot).isEmpty());
        active.item("file:///a", "file:///b", "File", 1, "Completed"); active.finish(0, {}); QVERIFY(active.error().isEmpty()); QVERIFY(active.path().startsWith(logs()+"/"));
        QVERIFY(QFileInfo::exists(active.path()));
        value.enabled = true; QVERIFY(saveSettings(value)); Writer next("Copy"); QVERIFY(next.path().startsWith(value.directory+"/")); next.finish(0, {});
    }
    void fourteenDayBoundaryAndWholeFamily() {
        const auto path = record(); QVERIFY(!path.isEmpty());
        QCOMPARE(clean(epoch+14*day-1), 0); QVERIFY(QFileInfo::exists(path));
        QCOMPARE(clean(epoch+14*day), 1); QVERIFY(!QFileInfo::exists(path));
        for (const auto &suffix : {".lease", ".access", "-wal", "-shm", "-journal"}) QVERIFY(!QFileInfo::exists(path+suffix));
        QCOMPARE(clean(epoch+15*day), 0);
    }
    void retainedFromEndInsteadOfCreation() {
        const auto path = record(); QCOMPARE(clean(epoch+13*day), 0); QVERIFY(QFileInfo::exists(path)); QCOMPARE(clean(epoch+15*day), 1);
    }
    void retentionChangesDisableAndClockRollback() {
        const auto path = record(); auto value = settings(); value.retentionValue = 30; QVERIFY(saveSettings(value));
        QCOMPARE(clean(epoch+14*day), 0); QCOMPARE(clean(epoch-365*day), 0);
        value.cleanupEnabled = false; QVERIFY(saveSettings(value)); QCOMPARE(clean(epoch+365*day), 0); QVERIFY(QFileInfo::exists(path));
        value.cleanupEnabled = true; value.enabled = false; value.retentionValue = 7; QVERIFY(saveSettings(value)); QCOMPARE(clean(epoch+14*day), 1);
    }
    void runningReaderAndDisplayedProtection() {
        Writer active("Copy"); active.item("file:///x", "file:///y", "File", 1, "Running"); QVERIFY(active.flush());
        QCOMPARE(clean(epoch+365*day), 0); QVERIFY(QFileInfo::exists(active.path())); active.finish(0, {});
        const auto path = record(); QCOMPARE(clean(epoch+20*day, {path, active.path()}), 0);
        LogReadDatabase reader; reader.setDatabaseName(path); QVERIFY(reader.open());
        QCOMPARE(clean(epoch+20*day, {active.path()}), 0); QVERIFY(QFileInfo::exists(path));
        reader.close(); QCOMPARE(clean(epoch+20*day, {active.path()}), 1);
    }
    void leaseProtectionAndOrphanRecovery() {
        const auto path = record(epoch, true);
        const int fd = ::open(QFile::encodeName(path+".lease").constData(), O_RDONLY); QVERIFY(fd>=0); QVERIFY(::flock(fd, LOCK_EX|LOCK_NB)==0);
        QCOMPARE(clean(epoch+30*day), 0); ::close(fd);
        QCOMPARE(clean(epoch+14*day-1), 0); QCOMPARE(clean(epoch+14*day), 1);
    }
    void legacyLogsAndOldDirectories() {
        const auto old = record(epoch, false, true); auto value = settings(); value.directory = root.path()+"/other"; QVERIFY(saveSettings(value));
        const auto next = record(epoch+10*day); QCOMPARE(clean(epoch+14*day), 1); QVERIFY(!QFileInfo::exists(old)); QVERIFY(QFileInfo::exists(next));
        QCOMPARE(clean(epoch+24*day), 1);
    }
    void unrelatedSymlinkAndMalformedFiles() {
        const auto path = record(); const auto sentinel = root.path()+"/sentinel"; QFile target(sentinel); QVERIFY(target.open(QIODevice::WriteOnly)); target.write("keep"); target.close();
        QVERIFY(QFile::link(sentinel, path+"-wal")); QCOMPARE(clean(epoch+40*day), 0); QVERIFY(QFileInfo::exists(path)); QVERIFY(QFileInfo::exists(sentinel));
        QVERIFY(QFile::remove(path+"-wal"));
        const auto symbolic = logs()+"/2000-01-01_00-00-00-000_11111111-1111-1111-1111-111111111111.sqlite";
        QVERIFY(QFile::link(path, symbolic));
        QFile unrelated(logs()+"/unrelated.sqlite"); QVERIFY(unrelated.open(QIODevice::WriteOnly)); unrelated.write("keep"); unrelated.close();
        const auto fake = logs()+"/2000-01-01_00-00-00-000_22222222-2222-2222-2222-222222222222.sqlite";
        QFile malformed(fake); QVERIFY(malformed.open(QIODevice::WriteOnly)); malformed.write("not SQLite"); malformed.close();
        QCOMPARE(clean(epoch+40*day), 1); QVERIFY(QFileInfo(symbolic).isSymLink()); QVERIFY(QFileInfo::exists(fake)); QVERIFY(QFileInfo::exists(unrelated.fileName()));
        QVERIFY(target.open(QIODevice::ReadOnly)); QCOMPARE(target.readAll(), QByteArray("keep"));
    }
    void missingAndUnwritableFolders() {
        auto value = settings(); value.directory = root.path()+"/missing"; value.directories = {value.directory};
        QVERIFY(cleanupLogs(value, epoch+20*day)["errors"].toArray().isEmpty()); QVERIFY(!QFileInfo::exists(value.directory));
        const auto path = record(); QVERIFY(QFile::setPermissions(logs(), QFile::ReadOwner|QFile::ExeOwner));
        auto result = cleanupLogs(settings(), epoch+20*day);
        QVERIFY(QFile::setPermissions(logs(), QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
        if (getuid() != 0) { QCOMPARE(result["deleted"].toInt(), 0); QVERIFY(QFileInfo::exists(path)); QVERIFY(!result["errors"].toArray().isEmpty()); }
    }
};
QTEST_GUILESS_MAIN(LogSettingsTest)
#include "log_settings.moc"
