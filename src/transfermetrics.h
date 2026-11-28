// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QJsonObject>
#include <QVector>
#include <optional>

// Presentation estimates only. Time is supplied by a monotonic clock, in seconds.
class TransferMetrics {
public:
    void observe(const QJsonObject &data, double now);
    void advance(double now);
    double graphSpeed() const { return m_graphSpeed; }
    // A held startup reading is for presentation only; one-second rate/ETA
    // windows keep their original anchors, cadence and values.
    std::optional<double> presentationSpeed() const {
        if (!m_rates.isEmpty() || (m_startupSpeed && m_stalled)) return m_graphSpeed;
        return m_startupSpeed;
    }
    double estimateSpeed() const { return m_etaSpeed; }
    bool stalled() const { return m_stalled; }
    std::optional<double> remainingSeconds() const;
private:
    struct Rate { double at, value, duration; };
    QVector<Rate> m_rates, m_accepted;
    double m_bytes = 0, m_total = 0, m_nativeSpeed = 0;
    double m_anchorBytes = 0, m_anchorTime = 0, m_lastProgress = 0;
    double m_startupAnchorBytes = 0, m_startupAnchorTime = 0;
    std::optional<double> m_startupSpeed;
    double m_activeTime = 0, m_graphSpeed = 0, m_etaSpeed = 0;
    double m_changeDuration = 0;
    int m_changeDirection = 0;
    double m_trendDuration = 0;
    int m_trendDirection = 0;
    bool m_initialized = false, m_running = false, m_stalled = false;
};
