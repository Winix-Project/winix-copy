// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>
namespace WinixExplorer::Colors {
// Initialize once per GUI process; the runtime never modifies the desktop theme.
void initialize();
QString settingsPath();
QString mode();
bool saveMode(const QString &mode, QString *error = nullptr);
void reload();
}
