/// @file
/// @brief The laws of impact: what the velocities of two bodies, or of one and a wall, are after they met.
/// @details Pure functions of velocities; where and when bodies meet is stepper.hpp's question. A normal is
/// always of length 1 and points towards the first body, away from what it met. Any unit of length does.
///
/// @code
///   using namespace prkos::schrodinger;
///   Vec2 back = bounced(velocity, wallNormal, /*restitution=*/.55, /*alongKeeps=*/.85);
///   Impact real = impact({ball, 1}, {pin, 3}, normal);        // momentum and energy are kept
///   Impact game = atOneSpeed(impact({a, 1}, {b, 1}, normal), {a, 1}, normal, length(a));
///   // the angles of the real impact, but both fly on as fast as the first came
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

namespace prkos::schrodinger {

/// @brief A body as an impact sees it.
struct Moving {
    math::Vec2 velocity{};
    double mass = 1; ///< Above 0; only the ratio of the two counts.
};

/// @brief The velocities after an impact.
struct Impact {
    math::Vec2 first{}, second{};
};

/// @brief Two smooth bodies meet: the sum of mass times velocity stays, only the parts along the normal
/// change.
/// @param restitution Share of the closing speed they part with: 1 keeps the energy too, 0 leaves none.
/// @return Their velocities as they are when they are not closing in on one another.
Impact impact(const Moving& first, const Moving& second, math::Vec2 normal, double restitution = 1);

/// @brief An impact's directions with one speed for both: for games in which nothing may be slowed down.
/// @details It is no law of nature: what is missing or left over in momentum is ignored. Where the new speeds
/// would drive the two into one another again, they share the way along the normal and stay in touch.
/// @param before The first body before the impact. One that the impact stops dead goes on that way.
Impact atOneSpeed(const Impact& after, const Moving& before, math::Vec2 normal, double speed);

/// @brief One body comes back from something that does not move.
/// @param restitution Share of the speed into it that comes out of it.
/// @param alongKeeps Share of the speed along it that is left.
/// @return The velocity as it is when it does not lead into the wall.
math::Vec2 bounced(math::Vec2 velocity, math::Vec2 normal, double restitution = 1, double alongKeeps = 1);

/// @return The velocity's direction at this speed; without a direction, that of `otherwise` (or zero).
math::Vec2 withSpeed(math::Vec2 velocity, double speed, math::Vec2 otherwise = {});

} // namespace prkos::schrodinger
