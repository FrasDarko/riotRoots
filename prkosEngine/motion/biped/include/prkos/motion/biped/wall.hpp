/// @file
/// @brief The wall slide: hanging on a wall, both shoe tips on it, one hand planted above the shoulder,
/// the other arm back for balance - the pose a wall jump starts from.
/// @details The shoe tips sit `Tuning::wall.feet` cm above the box's bottom on the wall's surface (the
/// higher one on the leg whose hip is the farther from the wall: the cheat turns the pelvis), `off` cm
/// out from it, the soles pitched up toward `pitch`, the toes bent against it, the knees turned out of it
/// by the legs' inverse kinematics. The arm whose shoulder is nearer the wall is planted (chosen once and
/// kept for the slide): its wrist `wrist` cm above the shoulder, the forearm against the wall - an empty
/// hand lays its palm on it instead, the fingers up. The trunk leans back from the wall; the centre of mass
/// is where the standing body's is over the box. What the hands hold is kept out of the wall and, in the
/// picture, off the face.
///
/// Entering from another generator, `wallStart` hands over the last pose drawn: the shoe tips go from
/// where that pose had them (relative to its box) to their places on the wall in `Tuning::wall.enter` s,
/// always on the open side of the wall, the pelvis and the root likewise; a turn left from a salto or the
/// aerial goes back to upright.
///
/// Units are the world's (game units of 4 cm, y down), joint angles in degrees.
///
/// @code
///   using namespace prkos::biped;
///   WallState slide;
///   wallStart(slide, WallEntry{.pose = lastPose, .x = boxX, .y = boxY});   // on catching the wall
///   auto face = [&](double /*y*/) -> std::optional<double> { return wallX; };
///   // every frame on the wall:
///   Pose pose = wall(body, tuning, slide, WallInput{.x = x, .y = y, .side = +1, .surface = face,
///                                                   .dtSeconds = dt, .yawDeg = 0});
/// @endcode
#pragma once

#include "prkos/math/oblique.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/props.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <optional>

namespace prkos::biped {

/// @brief A wall's surface at world height y (units, y down): its x, or none where there is no wall
/// (above its top). Prototype: `surf(yWorld)`.
using WallQuery = FunctionRef<std::optional<double>(double y)>;

/// @brief What the wall slide enters from: the last pose drawn and its box's bottom, and a turn left
/// about her lateral axis (a salto's, the aerial's) with the time it takes to go. Prototype: `st.prev`.
struct WallEntry {
    Pose pose{};
    double x = 0;
    double y = 0;
    double spin = 0;        ///< rad: the pose's turn left; 0: none.
    double spinSeconds = 0; ///< s: back to upright in this time.
};

/// @brief The entry measured on the first frame: where the last pose had the shoe tips (relative to its
/// box), their pitch against the standing foot's (deg), the toes' bend (deg), the knees' directions, the
/// pelvis's angles and the root's place against this generator's. Prototype: `st.from`.
struct WallFrom {
    std::array<math::Vec2, 2> tip{};
    std::array<double, 2> pitchDeg{};
    std::array<double, 2> toesDeg{};
    std::array<std::optional<math::Vec3>, 2> knee{};
    rig::JointParams pelvis{};
    std::optional<math::Vec3> root{}; ///< Set on the first placement.
};

/// @brief What a wall frame ran with. Prototype: `st.params`.
struct WallParams {
    double side = 1;
    Side arm = Side::Right; ///< The planted arm.
};

/// @brief What `wall` keeps between frames. Prototype: `st`.
struct WallState {
    double tSeconds = 0; ///< Since the slide began.
    std::optional<WallEntry> entry{};
    std::optional<WallFrom> from{};
    std::optional<Side> arm{};         ///< The planted arm, chosen on the first frame.
    std::optional<WristAngles> palm{}; ///< An empty planted hand's wrist on the wall (`st.palmA`).
    /// Per attachment: the wrist's change that keeps it out of the wall (`st.prop`).
    std::array<WristAngles, rig::maxAttachments> prop{};
    WallParams params{};
};

/// @brief What `wall` reads each frame. Prototype: `wall(rig, st, inp)`'s `inp`.
struct WallInput {
    double x = 0; ///< The collision box's bottom (world units).
    double y = 0;
    double side = 1;                    ///< +1: the wall on the right, -1 on the left (0 counts as +1).
    std::optional<WallQuery> surface{}; ///< The wall's surface; where it gives none, `edge`.
    std::optional<double> edge{};       ///< The box side's x; unset: `x + 9 side`.
    double dtSeconds = 0;
    double yawDeg = 0;
    std::optional<Cheat> cheat{};
    /// Joint parameters of the standing pose (the template); unset: `namedPose("stand")`.
    std::optional<std::array<rig::JointParams, rig::maxBones>> base{};
    /// The picture's projection (only its shears: x + shearX z, y - shearY z), for keeping what the
    /// hands hold off the face; unset: shears 0 and 0.4.
    std::optional<math::ObliqueProjection> projection{};
};

/// @brief Starts a wall slide (resets `state`), entering from `entry` when given.
void wallStart(WallState& state, std::optional<WallEntry> entry = std::nullopt);

/// @brief The wall slide's pose for this frame: joint parameters with the legs' and the planted arm's
/// rotations from their inverse kinematics, the root placing the centre of mass over the box.
Pose wall(const Body& body, const Tuning& tuning, WallState& state, const WallInput& input);

/// @brief Back to the wall, heels and free left hand braced. The layers handle entry and slipping.
Pose bracedSlide(const Body& body, WallState& state, const WallInput& input);

} // namespace prkos::biped
