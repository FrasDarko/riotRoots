/// @file
/// @brief The surface of a level, found by probing a `SolidQuery`: where it is, which way it faces, how
/// far away it is along a ray or round an arc.
/// @details Feet, hands, claws and anything that rests on a level ask these questions. Lengths are in
/// the level's unit and steps are tuned for game units of 4 cm: probes advance in half units and are
/// then halved four times, so answers are good to 1/32 unit. Every function is pure and may be called
/// from any thread on a query that allows it.
///
/// @code
///   using namespace prkos::collision;
///   // the top of the ground below a foot: up while inside (at most 16 units), else down (at most 24)
///   if (auto top = surfaceOnLine(level, {x, yNear}, {0, -1}, 16, 24)) { footY = top->y; }
///   // the same with the surface's direction, for a claw or a ball
///   if (auto s = surfaceAlong(level, {x, y}, {0, -1}, 16, 24)) { normal = s->normal; }
/// @endcode
#pragma once
#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/vector.hpp"

#include <limits>
#include <optional>

namespace prkos::collision {

/// @brief The surface on the line through `point` along the unit `normal`.
/// @details From inside the level it goes out along the normal (at most `up`), from outside in against
/// it (at most `down`).
/// @return The surface point, or nothing when it is further than asked.
std::optional<math::Vec2> surfaceOnLine(SolidQuery solid, math::Vec2 point, math::Vec2 normal, double up,
                                        double down);

/// @brief A surface point with the direction the surface faces there.
struct SurfacePoint {
    math::Vec2 point;
    /// Unit normal out of the level, from the chord between two probes 1.5 units to either side (a
    /// bitmap's steps averaged). The probe's own normal when a side probe finds nothing.
    math::Vec2 normal;
    /// How far the surface bends there, in units: a step's corner or an edge. Infinite when a side probe
    /// finds nothing.
    double kink = std::numeric_limits<double>::infinity();
};
/// @brief `surfaceOnLine` with the surface's normal and bend.
std::optional<SurfacePoint> surfaceAlong(SolidQuery solid, math::Vec2 point, math::Vec2 normal, double up,
                                         double down);

/// @brief The distance from `point` to the level along the unit `direction`.
/// @return 0 when the point is inside the level; nothing when the level is further than `length`.
std::optional<double> rayDistance(SolidQuery solid, math::Vec2 point, math::Vec2 direction, double length);

/// @brief From inside the level, the distance along the unit `direction` to where it ends.
/// @return 0 when the point is outside the level; nothing when the level goes on beyond `length`.
std::optional<double> leaveDistance(SolidQuery solid, math::Vec2 point, math::Vec2 direction, double length);

/// @brief Where an arc met the level.
struct ArcHit {
    math::Vec2 point;
    math::Vec2 direction; ///< The chord's unit direction at the hit.
};
/// @brief The first point of the level met along an arc: how a leg finds a surface round a convex edge.
/// @param centre,radius The arc's circle.
/// @param startRad Start angle (x right, y down).
/// @param sweepRad Signed angle to turn by.
/// @param stepRad Angle of one chord.
/// @return Nothing when the arc is free, and when its start lies inside the level.
std::optional<ArcHit> arcCast(SolidQuery solid, math::Vec2 centre, double radius, double startRad,
                              double sweepRad, double stepRad);

} // namespace prkos::collision
