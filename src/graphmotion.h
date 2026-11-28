// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cmath>

namespace GraphMotion {
// A critically damped follower, bounded to confirmed endpoints on every step.
inline void advance(double &value, double &velocity, double target, double dt, double omega) {
    if (dt <= 0) return;
    const double before = value;
    if (velocity * (target - before) <= 0) velocity = 0;
    const double offset = value - target;
    const double term = (velocity + omega * offset) * dt;
    const double decay = std::exp(-omega * dt);
    value = std::clamp(target + (offset + term) * decay, std::min(before, target), std::max(before, target));
    velocity = (velocity - omega * term) * decay;
    if (value == target) velocity = 0;
}

inline double speedResponse(double current, double target) {
    // Quieten small fluctuations without delaying substantial rate changes.
    const double relative = std::abs(target - current) / std::max({current, target, 1.0});
    double blend = std::clamp((relative - .03) / .17, 0.0, 1.0);
    blend = blend * blend * (3 - 2 * blend);
    return 1.6 + .4 * blend;
}
}
