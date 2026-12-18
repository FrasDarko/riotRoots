/// @file
/// @brief The air: the pose from take-off to the landing - the take-off's extension, the tuck, a salto on a
/// double jump, the arms up in a fall, the legs reaching for the ground before the predicted contact.
/// @details The physics jumps on the press frame; the take-off's extension is shown in the first ~0.1 s
/// of the ascent instead of a counter-movement (`Tuning::air`, aerial_landing.md). Every duration is real
/// time and every pose a joint angle. The centre of mass stays on the physics path: the body is posed,
/// then placed so its centre of mass is where the standing body's would be over the collision box.
/// `air` predicts the landing each frame (when and where the box meets `AirInput::ground`) and reaches for
/// it `Tuning::air.tLand` s before; a salto planned by `airDouble` happens only when there is time for it.
///
/// `airStart` once on leaving the ground (the limbs blended from the pose on the ground into the air's
/// schedule; a roll's turn finished), `air` every frame, `airDouble` on a second take-off in the air.
/// Units are the world's (game units of 4 cm, y down; speeds in units/s), joint angles in degrees.
///
/// @code
///   using namespace prkos::biped;
///   AirState air;
///   airStart(body, tuning, air, AirStartInput{.kind = AirKind::Jump, .prevPose = lastPose,
///                                            .prevX = boxX, .prevY = boxY});
///   // every frame in the air:
///   Pose pose = prkos::biped::air(body, tuning, air, AirInput{.x = x, .y = y, .vx = vx, .vy = vy, .g = g,
///                                                             .dtSeconds = dt, .ground = ground});
///   // a second jump: airDouble(air, /*flip=*/true);
///   // on the ground: landing(tuning, vy, g, run) for the absorption (landing.hpp)
/// @endcode
#pragma once

#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/functionRef.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <optional>

namespace prkos::biped {

/// @brief How she left the ground. Prototype: `st.kind`, `'jump' | 'fall' | 'wall'`.
enum class AirKind {
    Jump, ///< A jump: the take-off's extension, then the tuck.
    Fall, ///< Walked or ran off a ledge: the legs loosely bent (at a run the stride goes on).
    Wall, ///< A wall jump: both legs extended back to the wall.
};

/// @brief What `airStart` starts from. Prototype: `airStart(rig, st, inp)`'s `inp`.
struct AirStartInput {
    AirKind kind = AirKind::Jump;
    /// The pose on the ground (the limbs, the trunk and the pelvis are blended from it); every joint of a
    /// pose counts - the prototype skips joints a pose does not list, here they are zero.
    std::optional<Pose> prevPose{};
    std::optional<double> prevX{}; ///< The box's bottom when that pose was drawn: the pelvis kept over it.
    std::optional<double> prevY{};
    std::optional<Side> lead{}; ///< Off a ledge at a run: the swing leg, leading.
    double run = 0;             ///< How much of a run it was, 0..1.
};

/// @brief A roll's turn finished in the air: the turn left (rad) and the tilt, gone in 0.18 s.
struct AirSpinCarry {
    double spin = 0;
    double tilt = 0;
    double tSeconds = 0;
};

/// @brief A salto in progress: its time, its progress u (0..1) and its planned duration.
struct AirFlip {
    double tSeconds = 0;
    double u = 0;
    double durationSeconds = 0;
};

/// @brief The pose on the ground's pelvis over the box, faded out after take-off.
struct AirCarry {
    double dy = 0;
    double dx = 0;
    double t0 = 0;
};

/// @brief The predicted landing as `air` saw it this frame.
struct AirLanding {
    double tSeconds = 0; ///< From now.
    double x = 0;
    double y = 0; ///< The ground's height there.
};

/// @brief What an air frame ran with. Prototype: `st.params`.
struct AirParams {
    double tLand = 0;  ///< s to the predicted contact (infinity when none).
    double wLand = 0;  ///< The legs' reach for the ground, 0..1.
    double wTuck = 0;  ///< The tuck, 0..1.
    double wUp = 0;    ///< The arms raised in a fall, 0..1.
    bool flip = false; ///< A salto is on.
};

/// @brief What `air` keeps between frames. Prototype: `st`. Set by `airStart`.
struct AirState {
    double tSeconds = 0; ///< Since take-off (or the second take-off).
    AirKind kind = AirKind::Jump;
    std::optional<Side> lead{};
    double run = 0;
    /// By bone: the joint parameters the limbs, the trunk and the pelvis are blended from.
    std::array<std::optional<rig::JointParams>, rig::maxBones> from{};
    std::optional<double> prevRootRel{};  ///< The ground pose's pelvis height over the box.
    std::optional<double> prevRootRelX{}; ///< And along it.
    std::optional<AirSpinCarry> spinCarry{};
    bool wantFlip = false; ///< A salto asked for: planned on the next frame's trajectory.
    std::optional<AirFlip> flip{};
    /// By bone: last frame's limbs, trunk and pelvis (a second take-off blends from them; `st.cur`).
    std::array<std::optional<rig::JointParams>, rig::maxBones> current{};
    std::optional<AirLanding> landing{};
    std::optional<double> y0{}; ///< The box's bottom on the first frame: a fall is measured from it.
    double wUp = 0;
    std::optional<AirCarry> carry{};
    AirParams params{};
};

/// @brief What `air` reads each frame. Prototype: `air(rig, st, inp)`'s `inp`.
struct AirInput {
    double x = 0; ///< The collision box's bottom (world units).
    double y = 0;
    double vx = 0; ///< Units/s, y down.
    double vy = 0;
    double g = 0;         ///< Gravity (units/s^2); no landing is predicted without it.
    double maxFall = 0;   ///< The fastest fall; 0: none.
    double halfWidth = 8; ///< The box's half width: the landing probed under -hw, 0, +hw.
    /// A vertical speed the physics sets itself (a jump's curve held): called with steps 0, 1, 2, ... of
    /// dt each; once it gives none, gravity takes over.
    std::optional<FunctionRef<std::optional<double>(int step, double dtSeconds)>> vyPath{};
    double dtSeconds = 0;
    double yawDeg = 0;
    std::optional<Cheat> cheat{};
    /// Joint parameters of the standing pose (the template); unset: `namedPose("stand")`.
    std::optional<std::array<rig::JointParams, rig::maxBones>> base{};
    std::optional<GroundQuery> ground{};
};

/// @brief Starts the air on leaving the ground (resets `state`).
void airStart(const Body& body, const Tuning& tuning, AirState& state, const AirStartInput& input);

/// @brief A second take-off in the air: a fresh extension and tuck from the pose it has now; `flip`: a
/// front salto, planned on the next `air` call when there is time for one.
void airDouble(AirState& state, bool flip = true);

/// @brief The air's pose for this frame: joint parameters (no rotations), the root placing the centre of
/// mass over the box, the salto's or the roll's turn (`spin`, `tilt`).
Pose air(const Body& body, const Tuning& tuning, AirState& state, const AirInput& input);

/// @brief A pose's turn about her lateral axis (rad), the world spin counted the way she faces.
/// Prototype: `spinOf(pp)`.
double spinOf(const Pose& pose);

} // namespace prkos::biped
