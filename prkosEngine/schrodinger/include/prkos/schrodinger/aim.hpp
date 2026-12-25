/// @file
/// @brief Which way to send a body so that it meets another one that moves.
///
/// @code
///   using namespace prkos::schrodinger;
///   if (const auto aim = aimAt(ball, /*speed=*/1125, /*gravity=*/75, bird, birdVelocity)) {
///       velocity = aim->direction * 1125;        // it is at aim->place after aim->seconds
///   }
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <optional>

namespace prkos::schrodinger {

/// @brief The way to a target.
struct Aim {
    math::Vec2 direction{}; ///< To set off in, of length 1.
    math::Vec2 place{};     ///< Where the two meet.
    double seconds = 0;     ///< When.
};
/// @brief The flat way of a body that sets off at this speed and falls, to a target that moves evenly.
/// @param gravity Downwards (y down). @param speed Above 0.
/// @return Nothing when it is too slow to get there, or is there already.
std::optional<Aim> aimAt(math::Vec2 from, double speed, double gravity, math::Vec2 target,
                         math::Vec2 targetVelocity = {});

} // namespace prkos::schrodinger
