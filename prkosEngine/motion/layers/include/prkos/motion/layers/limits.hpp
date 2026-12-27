/// @file
/// @brief Keeps the joints of a drawn pose near what a body can do.
/// @details The generators' poses are always within the joints' ranges. Shapes, turns of the trunk and
/// changes from one to the other are not, and some are meant to be more than a body does. So a joint may go
/// `beyondDeg` over its range and no further, and what is too much for one joint of the trunk or the
/// neck goes into the next.
///
/// What has its place in the world keeps it: the bat and its arm, and the limbs that `Contacts` holds, are
/// put there afterwards. An upper arm may be turned about itself as far as its forearm asks for: held back,
/// it would take the forearm somewhere else.
///
/// @code
///   layers::limitLimbs(body, rules, 1, pose);        // before the pose is held back to its speed
///   layers::limitTrunk(body, rules, 1, pose);        // after the bat has bent the trunk
///   late = layers::holdBack(body, last, lastAt, at, 18, {}, pose);   // what hangs on the trunk comes after
///   it
/// @endcode
#pragma once
#include "prkos/motion/layers/neutralPose.hpp"

#include <array>

namespace prkos::layers {

struct LimitRules {
    double beyondDeg = 16; ///< Over the end of a joint's range; a narrow one becomes twice as wide at most.
    bool operator==(const LimitRules&) const = default;
};

/// @brief Share the bend between neck and head, including after following a strike.
void limitLook(const biped::Body& body, const LimitRules& rules, double weight, NeutralPose& pose);

/// @brief Neck, head, legs, both upper arms and the rest of the free arm.
/// @param weight 0 leaves the pose as it is, 1 brings it all the way.
void limitLimbs(const biped::Body& body, const LimitRules& rules, double weight, NeutralPose& pose);

/// @brief The three joints of the spine. The chest, and all that hangs on it, stays where it is and as it is
/// turned; the hips move a little instead.
void limitTrunk(const biped::Body& body, const LimitRules& rules, double weight, NeutralPose& pose);

/// @brief How far head, free arm, right and left leg were drawn from where the pose had them, cm.
using Late = std::array<double, 4>;

/// @brief When the trunk goes round fast, the head, the legs and the arm without the bat come after it: no
/// joint of theirs further than `mostCm` from where it was drawn last, against her centre, unless the trunk
/// itself takes it there.
/// @param last,lastAt The pose drawn last and where it was. @param at Where `pose` will be.
/// @param still How far each has to stay behind yet: one that catches up does not get there at full speed.
/// @return How far each is behind now; 0 for one that was not held back.
Late holdBack(const biped::Body& body, const NeutralPose& last, const Placement& lastAt, const Placement& at,
              double mostCm, const Late& still, NeutralPose& pose);

/// @return How far a joint is over its range, degrees: the way it points, and its turn about itself.
struct Excess {
    double way = 0, turn = 0;
};
Excess excessOf(const biped::Body& body, biped::Bone bone, math::Quat local);

} // namespace prkos::layers
