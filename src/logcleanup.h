// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "logsettings.h"
#include <QJsonObject>
namespace WinixCopyLog {
// Explicit time makes retention tests deterministic without changing the OS clock.
QJsonObject cleanupLogs(const Settings &preferences, qint64 now, const QStringList &protectedPaths = {}, bool observeSettings = false);
int runCleanup(const QStringList &protectedPaths);
}
