/// @file
/// @brief Scalar shapes shared by everything that moves: clamps, blends and the easing curves of
/// procedural animation.
/// @details Every function is pure and inline. Arguments named `u` are a progress from 0 to 1.
///
/// @code
///   using namespace prkos::math;
///   double lift = bell(u);                         // a swing foot: 0 at both ends, 1 in the middle
///   double along = minimumJerk(u);                 // 0 -> 1 with no speed or acceleration at the ends
///   double turn = wrapPi(targetRad - currentRad);  // the shorter way round
/// @endcode
#pragma once
#include <cmath>
#include <numbers>

namespace prkos::math {

/// @return v limited to [lower, upper]; lower when the bounds are reversed.
constexpr double clamp(double v, double lower, double upper) {
    const double capped = upper < v ? upper : v;
    return lower > capped ? lower : capped;
}
constexpr double lerp(double a, double b, double t) {
    return a + (b - a) * t;
}
/// @brief The cubic smoothstep: 0 below 0, 1 above 1, flat at both ends.
constexpr double smoothstep(double x) {
    return x <= 0 ? 0 : x >= 1 ? 1 : x * x * (3 - 2 * x);
}
/// @brief The quintic minimum-jerk shape (Flash & Hogan 1985): 0 -> 1 with no speed or acceleration at
/// its ends.
constexpr double minimumJerk(double u) {
    return u <= 0 ? 0 : u >= 1 ? 1 : u * u * u * (10 - 15 * u + 6 * u * u);
}
/// @brief 64 u^3 (1 - u)^3: 0 at both ends, 1 in the middle, flat at its ends. A swing's lift.
constexpr double bell(double u) {
    return u <= 0 || u >= 1 ? 0 : 64 * u * u * u * (1 - u) * (1 - u) * (1 - u);
}
/// @brief A step carried from its old place to its new one: minimum jerk between `start` of the swing
/// and `end` before its finish.
constexpr double carry(double u, double start, double end) {
    return minimumJerk((u - start) / (1 - start - end));
}
/// @brief A step lifted and put down: up over the first `rise` of the swing, down over its last `fall`.
constexpr double hump(double u, double rise, double fall) {
    return minimumJerk(u / rise) * minimumJerk((1 - u) / fall);
}
/// @brief An angle in radians brought into [-pi, pi).
inline double wrapPi(double a) {
    a = std::fmod(a + std::numbers::pi, 2 * std::numbers::pi);
    if (a < 0) {
        a += 2 * std::numbers::pi;
    }
    return a - std::numbers::pi;
}

} // namespace prkos::math
