/// @file
/// @brief One damped spring step, the follower behind every smoothed quantity of a character.
///
/// @code
///   prkos::math::Spring lean;                          // position 0, speed 0
///   // every frame: follow the target at 18 rad/s, critically damped
///   lean = prkos::math::springStep(lean, targetDeg, 18, 1, dtSeconds);
/// @endcode
#pragma once

namespace prkos::math {

/// @brief A followed value and its rate of change.
struct Spring {
    double x = 0;
    double v = 0;
};

/// @brief Advance a damped spring by `dt` seconds toward `target`.
/// @param omega Natural frequency in rad/s.
/// @param zeta Damping ratio: 1 is critical, less overshoots.
/// @param referenceSpeed The damping acts on the speed relative to this (a moving target's own speed).
/// @param feedForward An acceleration added to the spring's own.
/// @note Semi-implicit Euler in sub-steps of at most 4 ms, so a long frame is as stable as a short one.
Spring springStep(Spring state, double target, double omega, double zeta, double dt,
                  double referenceSpeed = 0, double feedForward = 0);

} // namespace prkos::math
