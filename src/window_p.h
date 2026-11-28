// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Shared presentation policy; no job state or window ownership lives here.
#include "colors.h"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QLabel>
#include <QLinearGradient>
#include <QLocale>
#include <QPainter>
#include <QTextLayout>
#include <QUrl>
#include <cmath>

namespace WinixCopyUi {
inline constexpr int dialogWidth = 450;
inline constexpr int captionHeight = 30;
inline constexpr int graphHeight = 100;
inline constexpr int graphHeaderHeight = 20;
inline bool dark() { return WinixExplorer::Colors::dark(); }
inline QColor tone(const char *role,QPalette::ColorRole native=QPalette::Window){return WinixExplorer::Colors::color(role,qApp->palette(),native);}
inline QColor stateTone(const char *role,const char *semantic){return dark()?tone(role):WinixExplorer::Colors::semantic(semantic,qApp->palette());}
inline QColor bodyColor() { return tone("winixcopy.body",QPalette::Window); }
inline QColor textColor() { return tone("winixcopy.text",QPalette::WindowText); }
inline QString errorStyle() { return QStringLiteral("color: %1; margin-top: 8px;").arg(WinixExplorer::Colors::css(stateTone("winixcopy.errorText","negative"))); }
inline QColor borderColor() { return tone("winixcopy.border",QPalette::Mid); }
inline QColor progressBlue() { return tone("winixcopy.progress",QPalette::Highlight); }
inline QColor progressGreen() { return stateTone("winixcopy.success","positive"); }
inline bool completedSuccessfully(const QJsonObject &data) {
    return data["state"].toString()=="stopped" && !data["error"].toInt();
}
inline QLinearGradient progressBlueGradient(const QRectF &bounds) {
    QLinearGradient blue(bounds.topLeft(),bounds.bottomLeft());
    blue.setColorAt(0,progressBlue());blue.setColorAt(1,tone("winixcopy.progressEnd",QPalette::Highlight));
    return blue;
}
inline QColor accentColor(const QJsonObject &data) {
    if (data["error"].toInt()) return stateTone("winixcopy.error","negative");
    if (data["state"].toString() == "paused") return stateTone("winixcopy.paused","neutral");
    if (completedSuccessfully(data)) return progressGreen();
    return progressBlue();
}
inline double progressFraction(const QJsonObject &data) {
    if (data["state"].toString() == "stopped" && !data["error"].toInt()) return 1.0;
    const double native = qBound(0.0, data["percentage"].toDouble() / 100.0, 1.0);
    const double total = data["totalBytes"].toDouble(), processed = data["processedBytes"].toDouble();
    // Use sub-percent precision only when bytes describe the same progress phase.
    if (std::isfinite(total) && std::isfinite(processed) && total > 0 && processed >= 0) {
        const double precise = qBound(0.0, processed / total, 1.0);
        if (std::abs(precise - native) <= .015) return precise;
    }
    return native;
}
inline QString cleanText(QString text) { text.remove(QChar(0)); return text.left(4096); }
inline QString bytes(double amount) {
    amount = std::isfinite(amount) ? qMax(0.0, amount) : 0;
    const QStringList units{"bytes", "KB", "MB", "GB", "TB"};
    int unit = 0;
    while (amount >= 1024 && unit < units.size() - 1) { amount /= 1024; ++unit; }
    const int decimals = unit == 0 ? 0 : (amount < 10 ? 2 : (amount < 100 ? 1 : 0));
    return QLocale().toString(amount, 'f', decimals) + " " + units[unit];
}
inline QString sourcePath(const QString &value) {
    const QUrl url(value);
    return url.isLocalFile() ? url.toLocalFile() : (url.scheme().isEmpty() ? value : url.path());
}
inline QString folderName(const QString &value, const QString &fileName) {
    const QUrl url(value);
    QString path = sourcePath(value);
    if (path.endsWith('/')) path.chop(1);
    if (!fileName.isEmpty() && QFileInfo(path).fileName() == fileName) path = QFileInfo(path).path();
    QString name = QFileInfo(path).fileName();
    if (name.isEmpty() || name == ".") name = !url.host().isEmpty() ? url.host() : QDir::toNativeSeparators(path);
    return cleanText(name);
}
inline QString detailPath(const QString &value, const QString &fileName) {
    if(value.isEmpty())return {};
    QUrl url(value);
    if(!url.scheme().isEmpty()) {
        url=url.adjusted(QUrl::RemovePassword|QUrl::RemoveQuery|QUrl::RemoveFragment);
        if(!fileName.isEmpty()&&QFileInfo(url.path()).fileName()==fileName)
            url=url.adjusted(QUrl::RemoveFilename|QUrl::StripTrailingSlash);
        return cleanText(url.isLocalFile()?QDir::toNativeSeparators(url.toLocalFile()):url.toDisplayString());
    }
    QString path=value;
    if(!fileName.isEmpty()&&QFileInfo(path).fileName()==fileName)path=QFileInfo(path).path();
    return cleanText(QDir::toNativeSeparators(path));
}
class ElidedLabel : public QLabel {
public:
    using QLabel::QLabel;
    QSize minimumSizeHint() const override { return QSize(0, fontMetrics().height()); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setPen(palette().color(QPalette::WindowText));
        const auto visible=fontMetrics().elidedText(text(),property("elideMiddle").toBool()?Qt::ElideMiddle:Qt::ElideRight,width());
        QTextLayout layout(visible,font());
        QList<QTextLayout::FormatRange> formats;
        for(int part=1;part<=2;++part) {
            const int start=property(qPrintable(QString("highlightStart%1").arg(part))).toInt();
            const int length=property(qPrintable(QString("highlightLength%1").arg(part))).toInt();
            if(length>0&&start<visible.size()) {
                QTextLayout::FormatRange range;range.start=start;range.length=qMin(length,visible.size()-start);
                range.format.setForeground(progressBlue());formats.append(range);
            }
        }
        layout.setFormats(formats);layout.beginLayout();auto line=layout.createLine();line.setLineWidth(width());layout.endLayout();
        layout.draw(&painter,QPointF(0,(height()-line.height())/2.0));
    }
};
}

