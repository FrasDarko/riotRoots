/// @file
/// @brief The geometry of a two-bone limb reaching for a point: where its middle joint and its end lie.
/// @details Analytic (law of cosines) with a pole direction that says which way the middle joint bends
/// (Tolani et al. 2000). It knows no skeleton: a leg of a person, a leg of a walking machine and an arm
/// all use it, and build their joint rotations from the three points it returns.
///
/// @code
///   using namespace prkos::math;
///   TwoBoneLimits limits{.shortest = 2, .longest = 84.9, .softBand = 3};
///   TwoBoneReach leg = reachTwoBone(hip, footTarget, 43.7, 41.4, /*pole=*/{1, 0, 0}, limits);
///   // leg.middle is the knee, leg.end the ankle (footTarget, or as near as the leg gets)
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <optional>

namespace prkos::math {

/// @brief How far a two-bone limb may reach, and what to do where its direction is not defined.
struct TwoBoneLimits {
    double shortest = 0; ///< The end comes no nearer the root than this (a folded limb).
    double longest = 0;  ///< The end goes no further from the root than this (a straight limb).
    /// A band inside each limit: a target nearer a limit than it comes in exponentially, so the middle
    /// joint straightens or folds without a snap. Zero for a hard limit.
    double softBand = 0;
    /// The reach's direction when the target is the root itself; straight down (0, -1, 0) if unset.
    std::optional<Vec3> directionIfNone;
    /// The bend's direction when the pole lies along the reach; (1, 0, 0) if unset.
    std::optional<Vec3> poleIfNone;
};

/// @brief A solved limb.
struct TwoBoneReach {
    Vec3 middle;         ///< The middle joint (knee, elbow).
    Vec3 end;            ///< The limb's end: the target within the limits.
    Vec3 direction;      ///< Unit vector from the root toward the target.
    Vec3 pole;           ///< Unit vector in the bend plane, at right angles to `direction`.
    double distance = 0; ///< The target's distance from the root, before the limits.
};

/// @brief Solve a limb of bone lengths `upper` and `lower` rooted at `root` for `target`, its middle
/// joint bending toward `pole` (a direction, any length).
TwoBoneReach reachTwoBone(Vec3 root, Vec3 target, double upper, double lower, Vec3 pole,
                          const TwoBoneLimits& limits);

} // namespace prkos::math
