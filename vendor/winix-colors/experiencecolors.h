// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Dependency-free consumer API. The optional Experience runtime supplies the data.
#include <QApplication>
#include <QColor>
#include <QPalette>
#include <QVariantMap>
namespace WinixExplorer::Colors {
inline bool dark() { return qApp && qApp->property("winix.colors.mode").toString() == QLatin1String("Dark"); }
inline QColor color(const char *role, const QPalette &palette, QPalette::ColorRole systemRole = QPalette::Window,
                    QPalette::ColorGroup group = QPalette::Current)
{
    if (dark()) {
        const auto value = qApp->property("winix.colors.tokens").toMap().value(QLatin1String(role));
        if (value.isValid()) return value.value<QColor>();
    }
    return palette.color(group, systemRole);
}
inline QColor color(const char *role, QPalette::ColorRole systemRole = QPalette::Window)
{ return color(role, qApp->palette(), systemRole); }
inline QColor semantic(const char *role, const QPalette &palette)
{
    const auto value = qApp->property("winix.colors.semantic").toMap().value(QLatin1String(role));
    return value.isValid() ? value.value<QColor>() : palette.color(QPalette::Highlight);
}
// QColor::name() discards alpha. Use this when putting any token into QSS.
inline QString css(const QColor &c)
{ return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha()); }
}
