// SPDX-License-Identifier: GPL-3.0-or-later
#include "logsettings.h"
#include "configfile.h"
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryFile>
namespace WinixCopyLog {
QString configPath() {
    const auto desktop = qEnvironmentVariable("WINIXEXPLORER_DESKTOP_CONFIG_HOME");
    return (QDir::isAbsolutePath(desktop) ? desktop : QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)) + "/winixcopyrc";
}
QString defaultDirectory() {
    auto base = qEnvironmentVariable("WINIXCOPY_LOG_DIRECTORY");
    if (!QDir::isAbsolutePath(base)) {
        base = qEnvironmentVariable("WINIXEXPLORER_DESKTOP_STATE_HOME", qEnvironmentVariable("XDG_STATE_HOME"));
        if (!QDir::isAbsolutePath(base)) base = QDir::homePath() + "/.local/state";
        base += "/winixcopy/logs";
    }
    return QDir::cleanPath(base);
}
qint64 retentionMilliseconds(const Settings &value) {
    if (value.retentionValue < 1 || value.retentionValue > 36500) return 0;
    qint64 unit = 0;
    if (value.retentionUnit == "days") unit = 86400000;
    else if (value.retentionUnit == "hours") unit = 3600000;
    else if (value.retentionUnit == "minutes") unit = 60000;
    return value.retentionValue * unit;
}
Settings settings() {
    WinixCopyConfig::Snapshot ini(configPath());
    Settings value;
    value.enabled = ini.value("Logs/Enabled", true).toBool();
    value.directory = ini.value("Logs/Directory", defaultDirectory()).toString();
    if (!QDir::isAbsolutePath(value.directory)) value.directory = defaultDirectory();
    value.directory = QDir::cleanPath(value.directory);
    value.cleanupEnabled = ini.value("Logs/AutoDelete", true).toBool();
    bool validNumber = false;
    const bool hasUnits = ini.contains("Logs/RetentionValue") || ini.contains("Logs/RetentionUnit");
    value.retentionValue = ini.value(hasUnits ? "Logs/RetentionValue" : "Logs/RetentionDays", hasUnits ? QVariant() : QVariant(14)).toString().toInt(&validNumber);
    value.retentionUnit = hasUnits ? ini.value("Logs/RetentionUnit").toString() : QStringLiteral("days");
    if (!validNumber || !retentionMilliseconds(value)) {
        value.retentionValue = 14;
        value.retentionUnit = QStringLiteral("days");
    }
    value.directories = ini.value("Logs/Directories").toStringList();
    value.directories << value.directory << defaultDirectory();
    value.directories.removeDuplicates();
    return value;
}
bool saveSettings(const Settings &value, QString *error) {
    auto fail = [&](const QString &why) { if (error) *error = why; return false; };
    const qint64 duration = retentionMilliseconds(value);
    if (!QDir::isAbsolutePath(value.directory) || !duration)
        return fail("Choose an absolute log folder and a whole retention value between 1 and 36500, in days, hours or minutes.");
    const auto folder = QDir::cleanPath(value.directory);
    const bool existed = QDir(folder).exists();
    if (!QDir().mkpath(folder)) return fail("Cannot create the log folder: " + folder);
    if (!existed) QFile::setPermissions(folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QTemporaryFile probe(folder + "/.winixcopy-write-test-XXXXXX");
    if (!probe.open() || probe.write("Winix Copy") != QByteArray("Winix Copy").size() || !probe.flush()) return fail("Cannot write to the log folder: " + folder);
    auto directories = settings().directories;
    directories << folder;
    directories.removeDuplicates();
    // Older clients retain logs longer when the duration is less than a day.
    return WinixCopyConfig::update(configPath(),{{"Logs/Enabled",value.enabled},{"Logs/Directory",folder},
        {"Logs/AutoDelete",value.cleanupEnabled},{"Logs/RetentionValue",value.retentionValue},
        {"Logs/RetentionUnit",value.retentionUnit},{"Logs/RetentionDays",(duration+86400000-1)/86400000},
        {"Logs/Directories",directories}},{},error);
}
}
