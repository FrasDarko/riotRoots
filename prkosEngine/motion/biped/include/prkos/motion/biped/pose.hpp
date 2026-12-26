/// @file
/// @brief A biped's pose and its forward kinematics, with the rules a human body adds to a plain rig.
/// @details A `biped::Pose` is a `rig::Pose` plus what only this body has: the fingers' curl, breathing
/// and the hair's bend. `solve` runs the forward kinematics with two rules on top of the rig's:
///
/// - **Shoulder rhythm:** the clavicle follows the arm's elevation (see `ShoulderRhythm`).
/// - **Cheat toward the viewer:** hips, chest and head are turned a little toward the camera so a
///   side-on body reads better; the turn fades as she faces the viewer during a turn-around.
///
/// It also gives an empty hand its fingertip, the hand's farthest reach.
///
/// @code
///   using namespace prkos::biped;
///   Body body(defaultBodySpec());
///   Pose pose;
///   pose.joints = namedPose("stand");
///   pose = grounded(body, pose, /*x=*/120, /*floorY=*/300);    // soles on the floor
///   Solved her = solve(body, pose, {.cheat = Cheat{8, 16, 24}});
///   prkos::math::Vec3 batTip = her.attachments[body.attachment("bat")].end;
///   prkos::math::Vec3 leftHeel = her.points[sided(HeelR, Side::Left)];
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/rig/pose.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::biped {

/// @brief Where a biped is and how it is posed.
struct Pose : rig::Pose {
    /// An empty hand's fingers, per side: 1 at their resting bend, 0 flat. Unset means at rest.
    std::array<std::optional<double>, 2> curl{};
    double breath = 0;   ///< The chest's breathing expansion, 0 and up; for drawing.
    double hairBend = 0; ///< How far the hair's crest is swept back; for drawing.
    /// How far the bat is turned in the fingers toward its aimed grip (`batGrip`), 0..1; unset when the
    /// generator that made the pose does not handle the grip. The caller hands it to the next frame's
    /// generator, which turns it on from there (`gripStep`).
    std::optional<double> gripK{};
};

/// @brief Degrees by which parts of the body are turned toward the viewer.
struct Cheat {
    double pelvis = 0;
    double chest = 0;
    double head = 0;
};

/// @brief What `solve` applies besides the joint parameters.
struct SolveOptions {
    std::optional<Cheat> cheat;
    bool rhythm = true; ///< The clavicle follows the arm.
    bool limits = true; ///< Joints stay within their ranges.
};

/// @brief A solved biped pose: bones indexed by `Bone`, points by `Point`.
struct Solved : rig::Solved {
    /// An empty hand's fingertip in the world, per side; unset for a hand that holds something.
    std::array<std::optional<math::Vec3>, 2> fingertip{};
    std::array<double, 2> curl{1, 1}; ///< As solved, per side (meaningful for empty hands).
    double breath = 0;
    double hairBend = 0;
};

/// @brief Forward kinematics of a biped pose.
Solved solve(const Body& body, const Pose& pose, const SolveOptions& options = {});

/// @brief The pose with its root moved so that the lowest sole point is at world height `y`, the root
/// at `x` and depth 0.
Pose grounded(const Body& body, const Pose& pose, double x, double y, const SolveOptions& options = {});

/// @return How far the lowest point of her body - not of what she holds - is below the ground, world units;
/// negative while all of her is above it. The ground is `ground`'s under each part, near the height `y`, or
/// level at `y` without one and where it finds none.
/// @param arms Whether elbows, wrists and hands count.
double depthInGround(const Body& body, const Solved& solved, std::optional<GroundQuery> ground, double y,
                     bool arms = true);

/// @brief The bind pose a biped's skins are modelled in, solved: the A-pose (arms 45 degrees out to the
/// sides, everything else straight) with the root at the origin, facing +x, on the plain rig - no shoulder
/// rhythm, no turn toward the viewer, no limits. Skins loaded from files and generated ones
/// (`prkos::figures`) both stand in it.
rig::Solved bindPose(const Body& body);

/// @brief Joint parameters of a named test pose: "zero", "stand", "tpose", "raiseRight", "stride",
/// "tuck". @throws std::runtime_error for an unknown name.
std::array<rig::JointParams, rig::maxBones> namedPose(std::string_view name);
/// @brief The names `namedPose` knows, in display order.
std::vector<std::string> poseNames();

} // namespace prkos::biped
