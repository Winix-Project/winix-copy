// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QString>
#include <QtGlobal>

// Monotonic nanoseconds are supplied by the card, independently of display ticks.
// Keep fractional seconds across every report and pause/resume transition.
class JobDuration {
public:
    void observe(const QString &state, qint64 now) {
        if (m_finished) return;
        if (m_running) m_accumulated += qMax(qint64(0), now - m_startedAt);
        m_startedAt = now;
        m_running = state == QLatin1String("running");
        m_finished = state == QLatin1String("stopped");
    }
    qint64 milliseconds(qint64 now) const {
        return (m_accumulated + (m_running ? qMax(qint64(0), now - m_startedAt) : 0)) / 1000000;
    }
    QString text(qint64 now) const {
        const qint64 seconds = milliseconds(now) / 1000;
        return QStringLiteral("%1:%2:%3").arg(seconds / 3600, 2, 10, QLatin1Char('0'))
            .arg(seconds / 60 % 60, 2, 10, QLatin1Char('0')).arg(seconds % 60, 2, 10, QLatin1Char('0'));
    }
private:
    qint64 m_accumulated = 0, m_startedAt = 0;
    bool m_running = false, m_finished = false;
};
