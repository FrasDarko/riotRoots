/// @file
/// @brief Movement of a body's own: how something that floats, swims or hovers goes to a place.
///
/// @code
///   constexpr prkos::schrodinger::Steering lazy{.mostSpeed = 20};
///   velocity = steered(velocity, target - position, lazy, seconds);
///   position = position + velocity * seconds;
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <algorithm>

namespace prkos::schrodinger {

/// @brief How eagerly a body goes to a place. It slows down before it and does not swing past.
struct Steering {
    double mostSpeed = 1; ///< Units a second.
    double pull = 1.6;    ///< Speed for each unit of distance that is left, 1/s.
    double ease = 2.2;    ///< How quickly it takes up a new velocity, 1/s.
};
/// @param to From the body to where it wants to be.
/// @return Its velocity a step later.
inline math::Vec2 steered(math::Vec2 velocity, math::Vec2 to, const Steering& steering, double seconds) {
    math::Vec2 wanted = to * steering.pull;
    if (const double speed = length(wanted); speed > steering.mostSpeed) {
        wanted = wanted * (steering.mostSpeed / speed);
    }
    return velocity + (wanted - velocity) * std::min(1., steering.ease * seconds);
}

} // namespace prkos::schrodinger
