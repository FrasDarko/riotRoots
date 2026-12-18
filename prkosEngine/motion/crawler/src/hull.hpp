/// @file
/// @brief Private: the crawler's case against the level, and the body's place over its feet.
#pragma once
#include "frames.hpp"

#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/rigidFit.hpp"
#include "prkos/motion/crawler/state.hpp"

#include <array>
#include <optional>

namespace prkos::crawler::detail {

/// @brief How far along its up the case at `centre`, rolled by `rollRad`, has to rise to be out of the
/// level: its legs stretch and hold the body higher over a step's edge instead of the case being
/// pushed back off it.
/// @return 0 when it is out already; nothing when it is not out within `most` (a ceiling over it).
std::optional<double> clearUp(const Rig& rig, collision::SolidQuery solid, Vec2 centre, double rollRad,
                              double most);

/// @brief What pushing the case out of the level acts on besides its centre. Null members are left out
/// (the ghost of the way ahead has no velocities and keeps no contacts).
struct CaseResponse {
    std::array<Vec2*, 3> velocities{}; ///< Each loses its part into the level.
    Contacts* contacts = nullptr;      ///< Gets the directions pushed along.
    bool* resting = nullptr;           ///< Set when the case was pushed up off a floor.
};

/// @brief Push the case out of the level: up to four times, along the surface's normal where its
/// outline is deepest in.
void pushCaseOut(const Rig& rig, collision::SolidQuery solid, Vec2& centre, double rollRad,
                 const CaseResponse& response);

/// @brief The body over its feet.
struct FittedPose {
    double rollRad = 0; ///< The roll the feet ask for.
    Vec2 correction;    ///< The centre's offset to the fit, along the fitted up only.
};

/// @brief The body's roll and place from the fit of the neutral stance onto its feet's support and the
/// mean `meanNormal` of the surfaces they stand on.
/// @details The roll is the fit's where the feet spread along the body (both at one end determine
/// none), turned toward the normals' mean: all feet on a wall ahead, the body turns up it; on a
/// chimney's two walls the normals cancel and the fit alone decides. The roll is taken the shorter way
/// from `rollFrom`.
FittedPose fitPose(const Rig& rig, const math::RigidFit2& fit, Vec2 meanNormal, double rollFrom, Vec2 centre);

} // namespace prkos::crawler::detail
