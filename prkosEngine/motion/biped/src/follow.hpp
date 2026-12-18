// A value that follows a target by a critically damped spring, and JavaScript's rounding (private to
// prkos::biped). The prototype (src/actor/motion.js) writes the spring out at each use - the gait's lean,
// footprints, support level and pelvis, the slope's; the arithmetic here is that of every copy.
#pragma once

#include <cmath>

namespace prkos::biped::detail {

/// @brief One step of `dt` of a critically damped spring of rate `omega` (1/s): `x` (and its rate `v`)
/// toward `target`, which moves at `targetV` (exactly: the closed form for a target moving linearly).
/// Prototype: `y0 = x - (T - vT dt), c = v - vT + w0 y0, e = exp(-w0 dt); x = T + (y0 + c dt) e;
/// v = vT + (c - w0 (y0 + c dt)) e`.
inline void followCritically(double& x, double& v, double target, double omega, double dt,
                             double targetV = 0) {
    const double y0 = x - (target - targetV * dt);
    const double c = v - targetV + omega * y0;
    const double e = std::exp(-omega * dt);
    x = target + (y0 + c * dt) * e;
    v = targetV + (c - omega * (y0 + c * dt)) * e;
}

/// @brief JavaScript's `Math.round`: to the nearest integer, halves toward +infinity.
inline double roundHalfUp(double x) {
    const double r = std::floor(x);
    return x - r >= 0.5 ? r + 1 : r;
}

} // namespace prkos::biped::detail
