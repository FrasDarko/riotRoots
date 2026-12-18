/// @file
/// @brief The front aerial (the prototype keeps the first try's name, a cartwheel): a walkover in the air
/// with the legs straight and no hands, and its backward form off a wall jump.
/// @details The body stays in profile and turns forward once about its lateral axis (`Pose::spin`, as the
/// salto). The foot ahead pushes off (the lead), the one behind kicks up behind (the kick) and, over first,
/// lands first. The legs split, straight (`Tuning::cart.legs`), the back arched along the kick leg's line,
/// the arms bent in to the body. The turn is planned on the predicted landing - its rate ends it
/// `Tuning::cart.t2` s after the contact, or by `tMax` - slow, fast, slow; as the landing nears the kick leg
/// reaches down under her, flat-footed to the ground's slope, the lead leg to a running knee drive the
/// gait's swing goes on from, the pelvis and the trunk back to the take-off's.
///
/// Off a wall jump (`back`) the turn goes backward, away from the wall, in the picture's plane
/// (`Pose::wspin`), and at its top a half twist about the body's long axis (the yaw, from the one facing the
/// wall to the one facing the way she flies) turns her to face where she flies. A wall across her flight
/// (`wallSeconds`: when she would reach it): the turn done by then. A wall ahead (`CartwheelInput::wall`):
/// as it nears, the shoe tips go to their places on it as the wall slide has them; a shoe tip past a wall at
/// either side is held on its surface.
///
/// `cartStart` at the take-off; `cartwheel` every frame until `CartwheelState::done`: on the kick foot's
/// contact the gait (or the idle) takes over as from a jump, and with the turn done in the air the air's
/// fall. Units are the world's (game units of 4 cm, y down; speeds in units/s), joint angles in degrees.
///
/// @code
///   using namespace prkos::biped;
///   CartwheelState aerial;
///   cartStart(body, tuning, aerial, CartwheelStartInput{.prevPose = lastPose, .prevX = boxX,
///                                                      .prevY = boxY, .dir = +1});
///   // every frame until aerial.done:
///   Pose pose = cartwheel(body, tuning, aerial, CartwheelInput{.x = x, .y = y, .vx = vx, .vy = vy,
///                                                             .g = g, .dtSeconds = dt, .ground = ground,
///                                                             .onGround = onGround});
///   // draw it at aerial.yawDeg
/// @endcode
#pragma once

#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/props.hpp"
#include "prkos/motion/biped/tuning.hpp"
#include "prkos/motion/biped/wall.hpp"

#include <array>
#include <optional>

namespace prkos::biped {

/// @brief What `cartStart` starts from. Prototype: `cartStart(rig, st, inp)`'s `inp`.
struct CartwheelStartInput {
    /// The pose at the take-off (the limbs, the trunk, the pelvis, the hands, the clavicles and the toes
    /// blend from it); its higher (off a wall) or forward foot leads. Every joint of a pose counts - the
    /// prototype skips joints a pose does not list, here they are zero.
    std::optional<Pose> prevPose{};
    std::optional<double> prevX{}; ///< Its box's bottom: its pelvis's place over the box fades out.
    std::optional<double> prevY{};
    double dir = 1;    ///< The way she flies: +1 toward +x, < 0 toward -x.
    bool back = false; ///< Backward off a wall.
    /// s until she would reach a wall across her flight: the turn is done by then.
    std::optional<double> wallSeconds{};
    double yawDeg = 0; ///< Off a wall: the yaw facing it.
};

/// @brief A wall beside the flight: its side (+1: on the right, -1 on the left) and its surface.
struct CartwheelWall {
    double side = 1;
    std::optional<WallQuery> surface{};
};

/// @brief What an aerial frame ran with. Prototype: `st.params`.
struct CartwheelParams {
    double s = 0;          ///< The turn's progress, 0..1.
    double tLand = 0;      ///< s to the predicted contact as followed (0 at the contact).
    bool contact = false;  ///< The kick foot is down.
    double wallWeight = 0; ///< How far the feet have gone to the wall ahead, 0..1.
};

/// @brief What `cartwheel` keeps between frames. Prototype: `st`. Set by `cartStart`.
struct CartwheelState {
    double tSeconds = 0;
    double s = 0;   ///< The turn's progress, 0..1.
    double dir = 1; ///< The way she flies.
    bool back = false;
    double yaw0 = 0; ///< Off a wall: the yaw facing it...
    double yaw1 = 0; ///< ...and the one facing the way she flies.
    std::optional<double> wallSeconds{};
    Side lead = Side::Left;  ///< The leg that pushes off.
    Side kick = Side::Right; ///< The leg that kicks up behind and lands first.
    bool done = false;
    /// Per attachment: the wrist's change that keeps it out of the ground (`st.prop`).
    std::array<WristAngles, rig::maxAttachments> prop{};
    /// By bone: the joint parameters the aerial blends from.
    std::array<std::optional<rig::JointParams>, rig::maxBones> from{};
    std::optional<math::Vec2> prevRel{}; ///< The take-off pose's pelvis relative to its box, until placed.
    std::optional<math::Vec2> carry{};   ///< Its offset from the aerial's, fading out.
    double groundSeconds = 0;            ///< On the ground so long (`st.gT`).
    std::optional<double> landSeconds{}; ///< The predicted landing, followed (`st.tl`).
    std::optional<double> footSlope{};   ///< The ground's slope under the kick foot, followed (`st.gk`).
    std::optional<double> wallWeight{};  ///< The feet's way to the wall ahead, followed (`st.wW`).
    /// A shoe tip held out of a wall, by the wall's side (+1, -1) and the leg, easing out (`st.push`).
    std::array<std::array<double, 2>, 2> push{};
    /// By leg: the wall ahead's surface x at its foot's height on the wall, kept where it has none.
    std::array<std::optional<double>, 2> wallX{};
    std::optional<std::array<math::Vec3, 2>> feet{}; ///< The ankles (world), by side.
    double yawDeg = 0;                               ///< The yaw drawn (off a wall: the twist's).
    CartwheelParams params{};
};

/// @brief What `cartwheel` reads each frame. Prototype: `cartwheel(rig, st, inp)`'s `inp`.
struct CartwheelInput {
    double x = 0; ///< The collision box's bottom (world units).
    double y = 0;
    double vx = 0; ///< Units/s, y down.
    double vy = 0;
    double g = 0;       ///< Gravity (units/s^2); no landing is predicted without it.
    double maxFall = 0; ///< The fastest fall; 0: none.
    /// The box's half width: the landing probed under -hw, 0, +hw (unset: 8), a wall ahead's distance
    /// counted from the box's side (unset: from its middle) - the prototype's two defaults.
    std::optional<double> halfWidth{};
    /// A vertical speed the physics sets itself (a jump's curve held), as `AirInput::vyPath`.
    std::optional<FunctionRef<std::optional<double>(int step, double dtSeconds)>> vyPath{};
    double dtSeconds = 0;
    double yawDeg = 0; ///< The profile's (forward only; off a wall the aerial turns its own).
    std::optional<Cheat> cheat{};
    /// Joint parameters of the standing pose (the template); unset: `namedPose("stand")`.
    std::optional<std::array<rig::JointParams, rig::maxBones>> base{};
    std::optional<GroundQuery> ground{};
    bool onGround = false;                   ///< The physics' box is on the ground.
    double lag = 0;                          ///< How far the drawn box is above the physics' (world units).
    std::optional<CartwheelWall> wall{};     ///< A wall ahead.
    std::optional<CartwheelWall> wallBack{}; ///< The wall she leaves.
};

/// @brief Starts the aerial at the take-off (resets `state`).
void cartStart(const Body& body, const Tuning& tuning, CartwheelState& state,
               const CartwheelStartInput& input);

/// @brief The aerial's pose for this frame: joint parameters (a leg held to a wall by its rotations), the
/// turn (`spin`, or `wspin` off a wall, with the yaw in `state.yawDeg`) and the root placing the centre of
/// mass where the standing body's would be over the box.
Pose cartwheel(const Body& body, const Tuning& tuning, CartwheelState& state, const CartwheelInput& input);

} // namespace prkos::biped
