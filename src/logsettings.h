// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QString>
#include <QStringList>
namespace WinixCopyLog {
struct Settings {
    bool enabled = true;
    QString directory;
    bool cleanupEnabled = true;
    int retentionValue = 14;
    QString retentionUnit = QStringLiteral("days");
    QStringList directories;
};
QString configPath();
QString defaultDirectory();
Settings settings();
// Zero denotes an invalid value/unit. Conversion always uses 64-bit arithmetic.
qint64 retentionMilliseconds(const Settings &value);
bool saveSettings(const Settings &value, QString *error = nullptr);
}
