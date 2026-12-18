// What the hands hold kept out of a wall or a slope and, in the picture, off the face (private to
// prkos::biped). Ported from the prototype's src/actor/motion.js: the props' loop shared by wall and
// slide.
#pragma once

#include "prkos/math/oblique.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/props.hpp"
#include "prkos/motion/biped/tuning.hpp"
#include "propClear.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

namespace prkos::biped::detail {

/// @brief Each attachment kept out of `obstacle(centre, radiusCm)` (world units, > 0: in it) and out of
/// the head as the picture shows it (the projection's shears, default 0 and 0.4: in front of the face is
/// across it too; the head an 11 cm circle), the fist counted: `propClear` with `kept` per attachment.
/// A forearm set by its rotation (the planted arm's inverse kinematics) is turned into joint parameters
/// first: the twist search works on them. `r` is the pose as solved; `dtSeconds` limits the turn.
template <typename Obstacle>
void clearPropsOfObstacle(const Body& body, const Tuning& tuning, const Solved& r, Pose& pose,
                          std::array<WristAngles, rig::maxAttachments>& kept, double dtSeconds,
                          const std::optional<math::ObliqueProjection>& projection, Obstacle&& obstacle) {
    const double unitsPerCm = body.unitsPerCm();
    const double px = projection ? projection->shearX : 0;
    const double py = projection ? projection->shearY : 0.4;
    const math::Vec3 hc = r.points[HeadCentre];
    const double headX = hc.x + px * hc.z;
    const double headY = hc.y - py * hc.z;
    const auto penAt = [&](math::Vec3 c, double radiusCm) {
        const double qx = c.x + px * c.z;
        const double qy = c.y - py * c.z;
        return std::max(obstacle(c, radiusCm),
                        (11 + radiusCm) * unitsPerCm - std::hypot(qx - headX, qy - headY));
    };
    const auto& attachments = body.skeleton().attachments();
    for (std::size_t i = 0; i < attachments.size(); ++i) {
        const int forearm = body.skeleton().bone(attachments[i].bone).parent;
        if (pose.hasRotation(forearm)) {
            pose.joints[static_cast<std::size_t>(forearm)] = rig::quatToParams(
                body.skeleton().bone(forearm), pose.rotations[static_cast<std::size_t>(forearm)]);
            pose.clearRotation(forearm);
        }
        propClear(body, tuning, r, pose, std::nullopt, 0, static_cast<int>(i), kept[i], dtSeconds,
                  PenetrationQuery(penAt), true);
    }
}

} // namespace prkos::biped::detail
