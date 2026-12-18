/// @file
/// @brief Private: where a leg finds footing on the level.
#pragma once
#include "frames.hpp"

#include "prkos/collision/solidQuery.hpp"

#include <optional>

namespace prkos::crawler::detail {

/// @brief A place to stand: the surface point as drawn and the surface's unit normal there.
struct Foothold {
    Vec2 point;
    Vec2 normal;
};

/// @brief What a search needs to know about one leg and where its body is (or will be).
struct FootholdQuery {
    Vec2 place;       ///< Where the foot would like to stand, as drawn.
    Vec2 hip;         ///< The leg's hip, as drawn.
    Vec2 bodyUp;      ///< The body's up.
    double depth = 0; ///< The leg's depth between hip and foot, units.
    Vec2 out;         ///< The leg's way out from the body.
    /// The hip where the foot comes down, when that is known: the folded leg must clear it.
    std::optional<Vec2> hipAtTouchdown;
};

/// @brief A foothold for a leg near `query.place`.
/// @details The casts of procedural spiders: straight under the place (a floor, a slope), or where the
/// line from the hip meets the level (a wall ahead, a ceiling over a wall), the nearer of the two to
/// the place; if neither, round an arc about the hip from the leg's way out turned down past under the
/// body (over a ledge's edge its face, a wall's top, a chimney's wall). A foothold is in the leg's
/// reach, in sight of the hip, faces the body, is no steeper than `clingDeg` from the world's up and is
/// not an edge.
/// @return Nothing when the leg reaches no footing.
std::optional<Foothold> findFoothold(const Rig& rig, collision::SolidQuery solid, double clingDeg,
                                     const FootholdQuery& query);

} // namespace prkos::crawler::detail
