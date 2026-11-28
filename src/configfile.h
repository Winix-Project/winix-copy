// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QStringList>
#include <QVariantMap>

namespace WinixCopyConfig {
// QSettings caches INI files by filename, size and modification time. An
// atomic replacement can preserve both metadata values. Parse a private fresh
// snapshot with Qt's own codec, and serialize updates under its usual lock.
class Snapshot {
    QVariantMap m_values;
public:
    explicit Snapshot(const QString &path);
    QVariant value(const QString &key,const QVariant &fallback={}) const {return m_values.value(key,fallback);}
    bool contains(const QString &key) const {return m_values.contains(key);}
};
bool update(const QString &path,const QVariantMap &values,const QStringList &removed={},QString *error=nullptr);
}
