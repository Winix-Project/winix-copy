// SPDX-License-Identifier: GPL-3.0-or-later
#include "transfermetrics.h"
#include <algorithm>
#include <cmath>

namespace {
double nonnegative(double value) { return std::isfinite(value) ? std::max(0.0, value) : 0; }
double median(QVector<double> values) {
    std::sort(values.begin(), values.end());
    const auto n = values.size();
    return n % 2 ? values[n / 2] : (values[n / 2 - 1] + values[n / 2]) / 2;
}
double approach(double current, double target, double duration, double tau) {
    return current + (target - current) * -std::expm1(-duration / tau);
}
}

void TransferMetrics::observe(const QJsonObject &data, double now) {
    const double bytes = nonnegative(data["processedBytes"].toDouble());
    const bool running = data["state"].toString() == "running";
    if (m_initialized && bytes < m_bytes) *this = TransferMetrics{};
    if (!m_initialized) {
        m_anchorBytes = bytes;
        m_anchorTime = m_lastProgress = now;
        m_startupAnchorBytes = bytes;
        m_startupAnchorTime = now;
        m_initialized = true;
    }
    if (bytes > m_bytes) m_lastProgress = now;
    if (running != m_running) {
        // Never measure a pause as a slow transfer or accumulate catch-up samples.
        m_anchorBytes = bytes;
        m_anchorTime = now;
        m_startupAnchorBytes = bytes;
        m_startupAnchorTime = now;
        m_changeDuration = 0;
        m_changeDirection = 0;
        m_trendDuration = 0;
        m_trendDirection = 0;
        m_lastProgress = now;
    }
    if (!m_startupSpeed && m_rates.isEmpty() && running) {
        // Observe a real byte delta over at least one forwarding interval.
        // Repeated zero-delta reports exclude preparation from this first
        // reading. Do not consume/reset the regular estimator's interval.
        // Unchanged snapshots may be suppressed by the card. The regular
        // zero-progress timer still bounds any preparation we observed.
        const double duration = now - std::max(m_startupAnchorTime, m_anchorTime);
        if (bytes <= m_startupAnchorBytes) {
            m_startupAnchorBytes = bytes;
            m_startupAnchorTime = now;
        } else if (duration >= .2) {
            m_startupSpeed = nonnegative((bytes - m_startupAnchorBytes) / duration);
        }
    }
    m_bytes = bytes;
    m_total = nonnegative(data["totalBytes"].toDouble());
    m_nativeSpeed = nonnegative(data["speed"].toDouble());
    m_running = running;
    advance(now);
}

void TransferMetrics::advance(double now) {
    if (!m_initialized || !m_running) return;
    m_stalled = now - m_lastProgress >= 5;
    const double duration = now - m_anchorTime;
    if (duration < 1) return;
    // A late event is one interval with its real duration, never invented 1 s samples.
    const double rate = (m_total > 0 || m_bytes > 0)
        ? nonnegative((m_bytes - m_anchorBytes) / duration) : m_nativeSpeed;
    m_anchorTime = now;
    m_anchorBytes = m_bytes;
    // Preparation/connection time before the first useful rate must not make
    // a zero-speed history look like a confident completion estimate.
    if (rate <= 0 && m_rates.isEmpty()) return;
    m_activeTime += duration;
    while (!m_rates.isEmpty() && m_rates.first().at < m_activeTime - 30) m_rates.removeFirst();
    double accepted = rate;
    if (m_rates.size() >= 5) {
        QVector<double> values;
        for (const auto &sample : m_rates) values.append(sample.value);
        const double center = median(values);
        for (auto &value : values) value = std::abs(value - center);
        // A relative/absolute floor prevents a perfectly flat history (MAD=0)
        // from classifying every tiny fluctuation as a new regime.
        const double tolerance = std::max({3 * 1.4826 * median(values), center * .20, 32768.0});
        const double difference = rate - center;
        if (std::abs(difference) > tolerance) {
            const int direction = difference > 0 ? 1 : -1;
            if (direction != m_changeDirection) m_changeDuration = 0;
            m_changeDirection = direction;
            m_changeDuration += duration;
            // Brief anomalies have 15% influence. A persistent change acquires
            // full influence over seconds 3..7, using the unfiltered history.
            const double trust = std::clamp((m_changeDuration - 3) / 4, 0.0, 1.0);
            accepted = nonnegative(center + difference * (.15 + .85 * trust));
        } else {
            m_changeDirection = 0;
            m_changeDuration = 0;
        }
    }
    m_rates.append({m_activeTime, rate, duration});
    m_accepted.append({m_activeTime, accepted, duration});
    // Bound both time and count, even with pathological input clocks.
    while (!m_accepted.isEmpty() && m_accepted.first().at <= m_activeTime - 5) m_accepted.removeFirst();
    if (m_rates.size() > 64) m_rates.removeFirst();
    if (m_accepted.size() > 16) m_accepted.removeFirst();
    double weighted = 0, seconds = 0;
    for (const auto &sample : m_accepted) {
        const double overlap = std::min(sample.duration, sample.at - (m_activeTime - 5));
        weighted += sample.value * overlap;
        seconds += overlap;
    }
    const double recent = seconds > 0 ? weighted / seconds : accepted;
    if (m_rates.size() == 1) {
        m_graphSpeed = accepted;
        m_etaSpeed = recent;
    } else {
        m_graphSpeed = approach(m_graphSpeed, accepted, duration, 1.4);
        // A broad history may contain no statistical outlier while the recent
        // rate is consistently lower (e.g. an initial cache burst wears off).
        const double difference = recent - m_etaSpeed;
        if (std::abs(difference) > std::max(m_etaSpeed * .25, 32768.0)) {
            const int direction = difference > 0 ? 1 : -1;
            if (direction != m_trendDirection) m_trendDuration = 0;
            m_trendDirection = direction;
            m_trendDuration += duration;
        } else {
            m_trendDuration = 0;
            m_trendDirection = 0;
        }
        const double tau = m_changeDuration >= 5 || m_trendDuration >= 3 ? 3 : 8;
        m_etaSpeed = approach(m_etaSpeed, recent, duration, tau);
    }
    if (m_stalled) m_graphSpeed = approach(m_graphSpeed, 0, duration, 1);
}

std::optional<double> TransferMetrics::remainingSeconds() const {
    if (!m_running || m_stalled || m_activeTime < 5 || m_rates.size() < 3 || m_etaSpeed <= 0 || m_total <= m_bytes) return {};
    const double seconds = (m_total - m_bytes) / m_etaSpeed;
    return std::isfinite(seconds) ? std::optional<double>(seconds) : std::nullopt;
}
