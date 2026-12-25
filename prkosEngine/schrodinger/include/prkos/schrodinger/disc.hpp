/// @file
/// @brief A round body in a level and beside another: whether it touches, the way out, how far it gets.
/// @details The level is any `collision::SolidQuery`; a disc touches it with its centre or one of twelve
/// points round its rim. Things thinner than their spacing may stand between two of them. Any unit of length
/// does, as long as one call keeps to it. Every function is pure.
///
/// @code
///   using namespace prkos::schrodinger;
///   if (discTouches(level, centre, 3)) { push = wayOut(level, centre, 3); }
///   if (auto hit = sweepDisc(level, centre, velocity * seconds, 3)) { centre = hit->centre; }
///   if (auto met = discsMeet({a, wayA, 3}, {b, wayB, 3})) { a = a + wayA * met->share; }
/// @endcode
#pragma once
#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/vector.hpp"

#include <optional>

namespace prkos::schrodinger {

/// @return Whether a disc touches the level.
bool discTouches(collision::SolidQuery solid, math::Vec2 centre, double radius);

/// @return The way out of the level for a disc that touches it, of length 1; zero when there is none.
math::Vec2 wayOut(collision::SolidQuery solid, math::Vec2 centre, double radius);

/// @brief Where a disc on its way meets the level.
struct LevelHit {
    double share = 0;    ///< Of its way, 0 to 1, that it gets.
    math::Vec2 centre{}; ///< Its last free place.
    math::Vec2 normal{}; ///< Out of the level (`wayOut`); zero when the disc is deep inside.
};
/// @param longestStep It is looked at this often along the way: no longer than the level's finest detail.
std::optional<LevelHit> sweepDisc(collision::SolidQuery solid, math::Vec2 from, math::Vec2 way, double radius,
                                  double longestStep = .5);

/// @brief A disc and the straight way it goes in one step.
struct DiscWay {
    math::Vec2 from{}, way{};
    double radius = 1;
};
/// @brief Where two discs that move at the same time first touch.
struct Meeting {
    double share = 0;    ///< Of both ways, 0 to 1.
    math::Vec2 normal{}; ///< From the second towards the first, of length 1.
};
/// @return Nothing when they miss, or part from one another. Two that overlap and close in meet at 0.
std::optional<Meeting> discsMeet(const DiscWay& first, const DiscWay& second);

/// @brief Move a disc that slides along the level: the whole way, or the part of it along x or y that is
/// free.
/// @param velocity Loses the part that is blocked.
void slideDisc(collision::SolidQuery solid, math::Vec2& centre, math::Vec2& velocity, double radius,
               double seconds);

} // namespace prkos::schrodinger
