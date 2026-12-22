/// @file
/// @brief Private: one step of a crawler, as its stages and the values they share.
/// @details `Stepper` lives for one call of `step`. Its stages run in the order of `run` and each reads
/// what the earlier ones left in the members below; nothing here outlives the step. The stages are
/// spread over stepDrive.cpp (steering, the way ahead, the drive), stepBody.cpp (holding on, the body,
/// its springs, the clock), stepFeet.cpp (gripping and claw motion), stepRun.cpp (open ground),
/// stepGaze.cpp (stalks and gaze) and step.cpp (the legs and the pose).
#pragma once
#include "foothold.hpp"
#include "frames.hpp"

#include "prkos/motion/crawler/crawler.hpp"

#include <array>
#include <cstddef>
#include <optional>

namespace prkos::crawler::detail {

/// @brief The body at a place and roll with the present springs' offsets: where its legs would be.
struct Ghost {
    Vec2 centre;
    double roll = 0;
    Vec3 position; ///< The centre with the height's spring and the sway in depth.
    Quat rotation;
    Vec2 up;
    Vec2 forward;
    double along = 0; ///< Its distance along the way.
};

/// @brief The way ahead: the ghost's places from where the body is.
struct Way {
    std::array<Ghost, maxWayPoints> points;
    std::size_t count = 0;
    std::optional<double> end; ///< Where it ends, along it: no footing, or the case held.
    bool wedged = false;       ///< It ends because the ghost's case is held by the level.
    double off = 0;            ///< How far the body has gone along it since it was found.
    Vec2 start;                ///< The body's centre when it was found.
};

/// @brief How far the body goes in a time, and how fast it goes then.
struct Travel {
    double distance = 0;
    double speed = 0;
};

/// @brief Where a swing aims.
struct Aim {
    bool none = true; ///< No footing in the leg's reach.
    Vec2 point;       ///< As drawn.
    Vec2 normal;
    double depth = 0;  ///< The leg's depth.
    Vec3 bodyPosition; ///< The ghost's body at the touchdown.
    Quat bodyRotation;
};

/// @brief Where a foot let go at its leg's limit is dragged to.
struct Drag {
    Vec3 point;
    bool free = false; ///< The leg is no longer stretched: the foot reaches out again.
};

class Stepper {
public:
    Stepper(const Rig& rig, State& state, const StepInput& input, double dt);
    /// Every stage in order; leaves the pose in the state.
    void run();

private:
    // ---- stepDrive.cpp
    void takeSteering();
    void drive();
    void updateGait();
    Ghost ghost(Vec2 centre, double roll) const;
    Travel travel(double v0, double vWanted, double time) const;
    double halfStance(double speed) const;
    void buildWay(double v0, double vWanted, double swingSeconds);
    Ghost wayAt(double along) const;
    std::optional<Vec2> wayDirection() const;
    void wayAhead();

    // ---- stepRun.cpp
    // A height strip on a fixed grid along the nearest world axis. For a wall
    // we sample vertically, for a ceiling we sample with both axes reversed.
    // The rear half covers the trailing leg, the front also covers braking.
    struct Track {
        static constexpr double spacing = 2;
        static constexpr int rear = 56;
        static constexpr int front = 144;
        std::array<double, rear + front + 1> y;
        Vec2 axis{1, 0};
        Vec2 down{0, 1};
        Vec2 local(Vec2 p) const {
            return {math::dot(p, axis), math::dot(p, down)};
        }
        Vec2 world(Vec2 p) const {
            return axis * p.x + down * p.y;
        }
        double origin = 0;
        double direction = 1;
        int first = 0;
        int last = 0;

        double height(double x) const;
        double grade(double x, double halfSpan) const;
        double sample(int index) const {
            return y[static_cast<std::size_t>(rear + index)];
        }
    };
    void traceGround(double span, double ride, double look);
    double paceLimit(double span, double clear, double requested, double decel);
    void fitGround(double span, double ride);
    void checkGround();
    void runOnGround();
    void strideFeet();
    double strideOffset(std::size_t leg) const;
    Vec2 groundAt(double along) const;

    // ---- stepBody.cpp
    void tryJump();
    void holdOn();
    void moveBody();
    void fall();
    void walk();
    void settleBody();
    void runClock();
    Vec3 legPosition(Vec2 centre, double roll) const;
    double reachShare(Vec2 move) const;
    std::size_t standing() const;

    // ---- stepFeet.cpp
    void gatherFeet();
    void moveFeet();
    void curlClaws();
    Vec3 ankleOver(Vec3 foot, Vec2 normal) const;
    Vec3 outOfFold(std::size_t leg, Vec3 foot, Vec2 normal) const;
    Aim aim(std::size_t leg, double timeLeft, const Vec3* keep);
    double reachMargin(std::size_t leg, Vec2 direction) const;
    bool atLimit(std::size_t leg, Vec3 foot, Vec2 normal, bool farOnly) const;
    void startSwing(std::size_t leg, double swingSeconds, const Aim& target);
    bool inLevel(Vec3 point) const;
    Drag dragTo(std::size_t leg, Vec3 foot) const;
    void airFoot(std::size_t leg);
    void liftStandingFeet();
    void swingFoot(std::size_t leg);
    std::size_t swinging() const;
    double carryAt(double u) const;
    double humpAt(double u) const;

    // ---- stepGaze.cpp
    void aimEyes();

    // ---- step.cpp
    void solveLegs();

    const Rig& rig_;
    State& st_;
    const StepInput& inp_;
    collision::SolidQuery solid_;
    const GaitTuning& gait_;
    const BodyTuning& body_;
    const DriveTuning& drive_;
    const WayTuning& wayTuning_;

    // The step's constants.
    double dt_ = 0;
    double springRate_ = 1; ///< Spring rates: ~sqrt(k / m), slower for a heavier and a larger one.
    double accel_ = 0;      ///< The drive's acceleration at this mass, u/s^2.
    double brake_ = 0;      ///< Its braking.
    double speed_ = 0;      ///< The speed the steering asks for, u/s.
    std::array<double, legCount> legDepth_{}; ///< Each leg's neutral depth, world z.
    GaitOptions gaitOptions_;
    Vec2 up0_;      ///< The body's up at the step's start.
    Vec2 forward0_; ///< And its forward.

    // The steering.
    double steerLength_ = 0;
    Vec2 steer_; ///< Unit, or zero when nothing is pointed.

    // The drive.
    Track track_;
    double bend_ = 0; ///< A tighter stance over a crest or a hollow.
    double rollAhead_ = 0;
    double transferSpeed_ = 0;          ///< Distance a planted pair can cover in one swing, per second.
    Vec2 ground_;                       ///< Ground directly below the centre at the start of this tick.
    Vec2 tangent_;                      ///< Unit tangent in the direction of the front legs.
    std::optional<double> groundLimit_; ///< Speed allowing a return to grip before an obstacle.
    double advance_ = 0;                ///< Signed travel along that tangent during the tick.
    bool hasWay_ = false;
    Way way_;
    bool capped_ = false;     ///< Stopped at the way's end.
    bool stalled_ = false;    ///< Pushed and not going for 0.2 s.
    double anticipation_ = 0; ///< The crouch the way ahead asks for.
    double posture_ = 1;      ///< 1 where the way goes on straight.
    double driveSpeedLimit_ = 0;
    double aimSpeed_ = 0;    ///< The speed the feet are aimed by.
    double groundSpeed_ = 0; ///< The body's speed over its surface, u/s; 0 in the air.
    GaitParams gp_;
    bool moving_ = false;
    double impact_ = 0; ///< The speed into the surface when it held on again.

    // The body as drawn, for the clock and the feet.
    double drawnRoll_ = 0;
    Vec2 up_;
    Vec2 forward_;
    Vec3 position_;
    Quat rotation_;
    std::array<Vec2, legCount> neutralDrawn_{}; ///< Each leg's neutral place, as drawn.
    std::array<double, legCount> offsets_{};    ///< Each leg's lift-off in the cycle.
    std::array<double, legCount> errors_{};     ///< Each standing foot's distance from its place.
    double tolerance_ = 0;
    double phaseBefore_ = 0;
    std::array<Vec3, legCount> hips_{};
    Vec3 bodyVelocity_;

    // The feet's limits.
    double foldRadius_ = 0;
    Vec3 depthWay_;        ///< Unit direction along the projection's depth: a move along it is not seen.
    double holdReach_ = 0; ///< A foot is dragged at this distance from its hip.
};

/// @brief Put the feet on the level about the state's start (the first step after `place`).
void resetState(const Rig& rig, State& state, const StepInput& input);

/// Restart glances and springs at the new spawn.
void resetGaze(State& state);

} // namespace prkos::crawler::detail
