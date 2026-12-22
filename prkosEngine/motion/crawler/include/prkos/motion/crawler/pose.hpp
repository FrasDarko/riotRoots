/// @file
/// @brief A crawler at one instant: where its body and the joints of its four legs are.
/// @details World coordinates are game units (4 cm), y downwards, z away from the viewer. A model point
/// m (cm, X to the +x end, Y up, Z right) lies at `position + 0.25 * rotate(rotation, m)`; `rotation`
/// is rotX(180 deg) * rotZ(pitchRad), so the pitch is the body's roll in the picture plane: 0 upright,
/// 90 degrees on a wall to its right, 180 degrees under a ceiling.
///
/// @code
///   const prkos::crawler::Pose& pose = prkos::crawler::step(rig, state, input);
///   for (const prkos::crawler::LegPose& leg : pose.legs) {
///       drawBone(leg.base, leg.knee);       // femur
///       drawBone(leg.knee, leg.ankle);      // tibia
///       drawClaws(leg.foot, leg.contactNormal, leg.grip);
///   }
///   turnGears(pose.gearTurns);
/// @endcode
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/crawler/rig.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace prkos::crawler {

/// @brief What a foot is doing.
enum class FootMode : std::uint8_t {
    Stance, ///< Standing on the level.
    Swing,  ///< Carried to its next foothold.
    Air     ///< No footing: reaching out, or dragged by its leg.
};

/// @brief One leg's joints in the world.
struct LegPose {
    math::Vec3 hip;  ///< The hip's yaw joint.
    math::Vec3 base; ///< The coxa's end, where the femur starts.
    math::Vec3 knee;
    math::Vec3 ankle;
    math::Vec3 foot;          ///< The claws' contact: below the ankle along `contactNormal`.
    double grip = 0;          ///< The claws: 1 spread on a surface, toward 0.15 curled in as the foot swings.
    math::Vec2 contactNormal; ///< Unit normal of the surface under the foot, eased between surfaces.
    double miss = 0;          ///< How far the foot's target lies outside the leg's reach or fold, cm.
    FootMode mode = FootMode::Stance;
    std::optional<math::Vec3> swingTarget; ///< Where a swinging foot will land.
};

/// @brief A point of the predicted way: the body's centre and roll there.
struct WayPoint {
    math::Vec2 centre;
    double rollRad = 0;
};

/// The most points a way holds: where the body is and `WayTuning::steps` (at most 48) ahead.
inline constexpr std::size_t maxWayPoints = 49;

/// @brief Offsets from the model's keyed turn. Angles in radians, in the body's frame.
struct EyePose {
    double lean = 0;      ///< Stalk swing toward the +x end.
    double yaw = 0;       ///< Lamp swivel about the body's up.
    double pitch = 0;     ///< Lamp tilt toward the body's up.
    double shoulder = 0;  ///< First link rotation relative to the driven hub.
    double elbow = 0;     ///< Second link rotation relative to the first.
    double extension = 0; ///< Requested piston travel beyond the keyed position, metres.
    double pupil = 0;     ///< Extra swivel of the aperture in the glass.
};

/// @brief The two linkages share a drive but can aim independently.
struct Gaze {
    double turnOffset = 0;       ///< Added to the facing's 0..1 travel through a reversal.
    double tap = 0;              ///< Negative on wind-up and recoil, 1 at contact.
    std::array<EyePose, 2> eyes; ///< Left and right as seen facing the camera.
};

/// @brief The whole machine at one instant.
struct Pose {
    math::Vec3 position; ///< The body's centre as drawn: with its springs, dips and shifts.
    math::Quat rotation;
    double pitchRad = 0;  ///< The body's roll in the picture plane.
    double facingDeg = 0; ///< 0 when it goes toward its +x end, -180 toward the other; eased between.
    double gearTurns = 0; ///< The clockwork's clock, in gait cycles, signed by the way it goes.
    double gearRate = 0;  ///< Its rate, cycles per second.
    double timeSeconds = 0;
    Gaze gaze;
    std::array<LegPose, legCount> legs;
    GaitParams gait;
    bool air = false;     ///< Jumping or falling without support.
    bool attached = true; ///< Carried by its legs (the opposite of `air`).
    double speed = 0;     ///< Units per second along the surface or through the air.
    math::Vec3 seat;      ///< The centre of the rider's cradle.
    bool hasWay = false;  ///< A way ahead was predicted in this step.
    std::size_t wayCount = 0;
    std::array<WayPoint, maxWayPoints> way; ///< The first `wayCount` are valid.
};

/// @brief The machine standing in its neutral stance on level ground: its body's centre at the world's
/// origin, upright, its +x end toward +x, every foot on its neutral contact with the claws spread, the
/// clock at zero. The stance its 3D models are made in (`prkos::figures::crawlerModel`, the skin contract
/// in `prkos/character/README.md`).
Pose neutralPose(const Rig& rig);

/// @brief The body's axes in the picture plane at a roll.
struct BodyFrame {
    math::Vec2 up;      ///< The body's up.
    math::Vec2 forward; ///< The way its +x end points.
};
/// @return The frame at `rollRad` (y down: upright the up is (0, -1) and forward (1, 0)).
inline BodyFrame bodyFrame(double rollRad) {
    return {{-std::sin(rollRad), -std::cos(rollRad)}, {std::cos(rollRad), -std::sin(rollRad)}};
}

} // namespace prkos::crawler
