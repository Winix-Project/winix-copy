// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QVector>

// Progress is X, displayed bytes/second is Y. Keep the envelope of every
// subpixel progress bin, including its first and last observations in order.
class SpeedHistory {
public:
    void append(double fraction, double speed);
    void truncate(double fraction);
    const QVector<QPointF> &samples() const { return m_samples; }
    static double ordinate(double speed, double peak, const QRectF &plot);
    QPainterPath path(const QRectF &plot, double scale, bool anchorStart = false) const;
private:
    static constexpr int bins = 512;
    QVector<QPointF> m_samples;
};
