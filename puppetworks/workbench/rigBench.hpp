/// @file
/// @brief The Rig page's batter: the prototype's rig tool (tools/rig.html) without its drawing - a named
/// pose, the idle or the walk and run, posed every frame through the engine's pipeline.
/// @details The pipeline is the game's: a generator (`grounded` named pose, `biped::idle` or
/// `biped::gait`), then `biped::applyStyle` (follow-through, succession, exaggeration), `biped::lookAt`
/// (the head turned to a point, or let go), `biped::solve`. The controls are plain members
/// (`RigControls`); the actions the tool's buttons start (accelerate, brake, turn, step) are methods. Time
/// runs through `frame` (wall-clock time, scaled by the playback rate) or `step` (one 1/60 s).
///
/// Units as the rig's: game units of 4 cm, y down; speeds in m/s and angles in degrees at the controls.
///
/// @code
///   puppetworks::RigBench bench;
///   bench.controls.mode = puppetworks::RigMode::Gait;
///   bench.setSpeed(6);                                  // the Run button
///   bench.frame(1.0 / 60);                              // every drawn frame
///   const prkos::biped::Solved& her = bench.solved();   // to draw
///   for (const std::string& line : bench.status()) ...
/// @endcode
#pragma once
#include "prkos/motion/biped/gait.hpp"
#include "prkos/motion/biped/idle.hpp"
#include "prkos/motion/biped/look.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/style.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace puppetworks {

/// @brief What poses her.
enum class RigMode { Pose, Idle, Gait };

/// @brief Everything the Rig page's controls set.
struct RigControls {
    RigMode mode = RigMode::Idle;
    std::string poseName = "stand";        ///< The named pose the joint editor started from.
    double exertion = 0;                   ///< The idle's breathing: 0 rested ... 1 after a sprint.
    double speedMs = 1.4;                  ///< The gait's speed asked for.
    double accelerationMs2 = 6;            ///< Of "Accelerate to speed" and "Brake".
    double facingDeg = 0;                  ///< 0 right, -90 toward the viewer, -180 left.
    double turnSeconds = 0.2;              ///< A turn's time.
    double style = 0.5;                    ///< 0 measured ... 1 cartoon.
    prkos::biped::Cheat cheat{10, 20, 25}; ///< Pelvis, chest and head turned toward the viewer, degrees.
    bool limits = true;                    ///< Joints held within their ranges.
    bool rhythm = true;                    ///< The clavicles follow the arms.
    bool look = false;                     ///< The head follows `lookAtM`.
    prkos::math::Vec2 lookAtM{1.5, 1.6};   ///< Ahead of her and above the ground, metres.
};

/// @brief The batter on the rig bench.
class RigBench {
public:
    RigBench();

    const prkos::biped::Body& body() const {
        return body_;
    }
    const prkos::biped::Tuning& tuning() const {
        return tuning_;
    }

    RigControls controls;

    /// @brief The joint parameters the Pose mode shows (the named pose, then the joint editor's changes).
    const std::array<prkos::rig::JointParams, prkos::rig::maxBones>& joints() const {
        return joints_;
    }
    /// @brief One joint parameter changed in the joint editor: the mode becomes Pose.
    void setJoint(int bone, int component, double degrees);
    /// @brief The named pose into the joint editor (`biped::poseNames`).
    void loadPose(const std::string& name);
    /// @brief Every joint to zero.
    void resetJoints();

    void setMode(RigMode mode);
    /// @brief A speed button or the slider: the speed at once (no ramp); the mode becomes Gait.
    void setSpeed(double metresPerSecond);
    /// @brief From 0.3 m/s up to the speed set, at the acceleration set.
    void accelerate();
    /// @brief Down to 0.3 m/s at the acceleration set.
    void brake();
    /// @brief A facing button or the slider: at once, no turn.
    void setFacing(double degrees);
    /// @brief Turn to face the other way over `turnSeconds` (smoothstep).
    void turn();
    /// @brief A drawn frame: so much time of play passes, held to 1/20 s; none while it is paused.
    void frame(double seconds);
    /// @brief Something the pose depends on changed: pose her again on the next `solved`.
    void changed() {
        dirty_ = true;
    }

    /// @return The pose drawn: generator, style, look.
    const prkos::biped::Pose& pose();
    /// @return It solved.
    const prkos::biped::Solved& solved();
    /// @return The options it was solved with.
    prkos::biped::SolveOptions solveOptions() const;

    double currentSpeedMs() const {
        return speedMs_;
    }
    bool turning() const {
        return turn_.has_value();
    }
    /// @return By side: whether the foot stays where it is on the ground in the pose drawn.
    std::array<bool, 2> feetStand() const {
        const auto& feet = gaitState_.feet;
        return mode() == RigMode::Gait ? std::array{feet[0].stance, feet[1].stance} : std::array{true, true};
    }
    /// @return Where she is along the walk, game units (the view follows it).
    double walkedX() const {
        return mode() == RigMode::Gait ? walkedX_ : 0;
    }
    double idleSeconds() const {
        return idleSeconds_;
    }
    RigMode mode() const {
        return controls.mode;
    }

    /// @return The status lines the prototype writes under its playback buttons, rewritten in place.
    const std::vector<std::string>& status();

private:
    void advance(double seconds);
    void update();
    double walkVelocity() const;

    prkos::biped::Body body_;
    prkos::biped::Tuning tuning_{};
    prkos::biped::StyleTuning styleTuning_{};
    prkos::biped::LookTuning lookTuning_{};
    std::array<prkos::rig::JointParams, prkos::rig::maxBones> joints_{};
    std::array<prkos::rig::JointParams, prkos::rig::maxBones> stand_{};
    prkos::biped::IdleState idleState_{};
    prkos::biped::GaitState gaitState_{};
    prkos::biped::StyleState styleState_{};
    prkos::biped::LookState lookState_{};
    double idleSeconds_ = 0;
    double walkedX_ = 0;
    double speedMs_ = 1.4;
    std::optional<double> ramp_{};
    double lastDt_ = 0;
    struct Turn {
        double from, to, seconds;
    };
    std::optional<Turn> turn_{};
    bool dirty_ = true;
    prkos::biped::Pose pose_{};
    prkos::biped::Solved solved_{};
    std::vector<std::string> status_;
};

} // namespace puppetworks
