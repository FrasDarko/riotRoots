/// @file
/// @brief Whether a moving segment hits a moving round thing between two frames.
/// @details A striker (a bat's barrel, a blade, a tail) is a segment that moves a long way in one frame,
/// and what it should hit moves too: testing one instant misses. Both are taken to move evenly between
/// the two frames and are tested at seven instants from the first to the second.
///
/// The test is in the plane of the picture: a caller whose striker has depth projects its ends first
/// (`math::ObliqueProjection::project`), so that what the striker covers on the screen is what it hits.
///
/// @code
///   using namespace prkos::ballistics;
///   Segment before{proj.project(barrelBase0), proj.project(barrelTip0)};
///   Segment now{proj.project(barrelBase1), proj.project(barrelTip1)};
///   if (auto at = sweptSegmentHit(before, now, ballBefore, ballNow, ballRadius + barrelRadius)) {
///       // struck: *at is where the ball's centre was
///   }
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <optional>

namespace prkos::ballistics {

/// @brief A straight striker at one instant.
struct Segment {
    math::Vec2 a;
    math::Vec2 b;
};

/// @brief The first of seven instants between two frames at which the segment is no farther than
/// `radius` from the centre.
/// @param before,now The segment at the two frames.
/// @param centreBefore,centreNow The round thing's centre at the two frames.
/// @param radius The distance that counts as a hit: the thing's radius plus the striker's thickness.
/// @return The centre at that instant; nothing when they do not meet at any of the seven.
std::optional<math::Vec2> sweptSegmentHit(const Segment& before, const Segment& now, math::Vec2 centreBefore,
                                          math::Vec2 centreNow, double radius);

} // namespace prkos::ballistics
