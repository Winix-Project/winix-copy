// SPDX-License-Identifier: GPL-3.0-or-later
#include "speedhistory.h"
#include <algorithm>
#include <cmath>

void SpeedHistory::truncate(double fraction) {
    while (!m_samples.isEmpty() && m_samples.last().x() > fraction) m_samples.removeLast();
}

void SpeedHistory::append(double fraction, double speed) {
    if (!std::isfinite(fraction) || !std::isfinite(speed)) return;
    const QPointF sample(std::clamp(fraction, 0.0, 1.0), std::max(0.0, speed));
    truncate(sample.x());
    if (!m_samples.isEmpty() && m_samples.last() == sample) return;
    m_samples.append(sample);
    const auto bin = [](double x) { return std::min(bins - 1, static_cast<int>(x * bins)); };
    qsizetype first = m_samples.size() - 1;
    while (first > 0 && bin(m_samples[first - 1].x()) == bin(sample.x())) --first;
    if (m_samples.size() - first <= 4) return;
    qsizetype minimum = first, maximum = first;
    for (qsizetype i = first + 1; i < m_samples.size(); ++i) {
        if (m_samples[i].y() < m_samples[minimum].y()) minimum = i;
        if (m_samples[i].y() > m_samples[maximum].y()) maximum = i;
    }
    QVector<qsizetype> keep{first, minimum, maximum, m_samples.size() - 1};
    std::sort(keep.begin(), keep.end());
    keep.erase(std::unique(keep.begin(), keep.end()), keep.end());
    QVector<QPointF> envelope;
    for (const auto i : keep) envelope.append(m_samples[i]);
    m_samples.resize(first);
    m_samples.append(envelope);
}

double SpeedHistory::ordinate(double speed, double peak, const QRectF &plot) {
    // The first horizontal grid line is 100%; the bottom border is zero.
    const double ceiling = std::min(plot.bottom(), plot.top() + 15.5);
    const double fraction = peak > 0 ? std::clamp(speed / peak, 0.0, 1.0) : 0;
    return plot.bottom() - fraction * (plot.bottom() - ceiling);
}

QPainterPath SpeedHistory::path(const QRectF &plot, double scale, bool anchorStart) const {
    QVector<QPointF> points;
    for (const auto &sample : m_samples) {
        points.append({plot.left() + plot.width() * sample.x(),
                       ordinate(sample.y(), scale, plot)});
    }
    if (anchorStart && !points.isEmpty() && points.first().x() > plot.left()) {
        // Anchor only the rendered start. Keep the measured observations and
        // every later progress position intact, including the current tip.
        // A single observation still needs an endpoint at its actual progress.
        if (points.size() == 1) points.prepend({plot.left(), points.first().y()});
        else points.first().setX(plot.left());
    }
    // Remove subpixel waviness along monotone runs, but make every turning
    // point mandatory. Unlike distance-only thinning, this cannot delete a
    // narrow peak/valley or round its height away from the recorded value.
    if (points.size() > 2) {
        QVector<bool> keep(points.size(), false);
        QVector<qsizetype> anchors{0};
        keep[0] = keep[points.size() - 1] = true;
        for (qsizetype i = 1; i + 1 < points.size(); ++i) {
            const double left = points[i].y() - points[i - 1].y();
            const double right = points[i + 1].y() - points[i].y();
            const bool turn = (left > 0 && right <= 0) || (left < 0 && right >= 0) || (left == 0 && right != 0);
            if (turn || points[i].x() - points[i - 1].x() <= 1e-9 || points[i + 1].x() - points[i].x() <= 1e-9) {
                keep[i] = true; anchors.append(i);
            }
        }
        anchors.append(points.size() - 1);
        QVector<QPair<qsizetype, qsizetype>> ranges;
        for (qsizetype i = 1; i < anchors.size(); ++i) ranges.append({anchors[i - 1], anchors[i]});
        while (!ranges.isEmpty()) {
            const auto [first, last] = ranges.takeLast();
            const double width = points[last].x() - points[first].x();
            if (last <= first + 1 || width <= 1e-9) continue;
            double error = .75;
            qsizetype farthest = -1;
            for (qsizetype i = first + 1; i < last; ++i) {
                const double line = points[first].y() + (points[last].y() - points[first].y()) * (points[i].x() - points[first].x()) / width;
                const double distance = std::abs(points[i].y() - line);
                if (distance > error) { error = distance; farthest = i; }
            }
            if (farthest >= 0) {
                keep[farthest] = true;
                ranges.append({first, farthest}); ranges.append({farthest, last});
            }
        }
        QVector<QPointF> simplified;
        for (qsizetype i = 0; i < points.size(); ++i) if (keep[i]) simplified.append(points[i]);
        points = std::move(simplified);
    }
    QPainterPath result;
    if (points.isEmpty()) return result;
    result.moveTo(points.first());
    // Shape-preserving cubic Hermite interpolation: pass through the knots,
    // with zero tangent at each extremum and no overshoot between observations.
    const auto tangent = [](double left, double right, double hLeft, double hRight) {
        if (left * right <= 0) return 0.0;
        const double w1 = 2 * hRight + hLeft, w2 = hRight + 2 * hLeft;
        return (w1 + w2) / (w1 / left + w2 / right);
    };
    for (qsizetype i = 1; i < points.size(); ++i) {
        const auto a = points[i - 1], b = points[i];
        const double h = b.x() - a.x();
        if (h <= 1e-9) { result.lineTo(b); continue; }
        const double slope = (b.y() - a.y()) / h;
        double left = slope, right = slope;
        if (i > 1) {
            const double previous = a.x() - points[i - 2].x();
            left = previous > 1e-9 ? tangent((a.y() - points[i - 2].y()) / previous, slope, previous, h) : 0;
        }
        if (i + 1 < points.size()) {
            const double next = points[i + 1].x() - b.x();
            right = next > 1e-9 ? tangent(slope, (points[i + 1].y() - b.y()) / next, h, next) : 0;
        }
        const double low = std::min(a.y(), b.y()), high = std::max(a.y(), b.y());
        result.cubicTo(a.x() + h / 3, std::clamp(a.y() + left * h / 3, low, high),
                       b.x() - h / 3, std::clamp(b.y() - right * h / 3, low, high), b.x(), b.y());
    }
    return result;
}
