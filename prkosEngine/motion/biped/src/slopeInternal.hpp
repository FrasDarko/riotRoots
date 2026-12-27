// One frame of the climb (private to prkos::biped): the prototype's `slope` is one function of some seven
// hundred lines whose parts share some eighty local values and closures; here those are the members of
// `SlopeFrame` and each part is a method, in the prototype's order. slope.cpp holds the frame's set-up, the
// trunk and the pelvis; slopeFeet.cpp the legs; slopeArms.cpp the hands, the arms and what they hold.
#pragma once
#include "common.hpp"
#include "limbs.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/biped/slope.hpp"
#include "prkos/motion/rig/ik.hpp"

#include <array>
#include <cmath>
#include <optional>
#include <unordered_map>

namespace prkos::biped::detail {

using math::Quat;
using math::Vec3;

/// A leg solved to a shoe tip. Prototype: `legTo`'s `{ qU, qL, qF, pitch, ank, knee, end }`.
struct SlopeLeg {
    Quat thigh{};
    Quat shank{};
    Quat foot{};
    double pitch = 0;
    Vec3 ankle{};
    Vec3 knee{};
};

/// `max(lo, min(hi, v))` as JavaScript has it: NaN stays NaN.
inline double clampJs(double lo, double hi, double v) {
    return std::isnan(v) ? v : std::max(lo, std::min(hi, v));
}

/// The minimum-jerk path's speed: 0 at both ends, 1 at the start (the quintic Hermite basis of a start
/// speed).
inline double minimumJerkVelocity(double u) {
    return u <= 0 || u >= 1 ? 0 : u - 6 * u * u * u + 8 * u * u * u * u - 3 * u * u * u * u * u;
}

/// A blend of two rotations of a joint in its angles (two swing angles and the twist), each within the
/// joint's range first: the ranges are boxes in the angles and the blend stays inside (a blend of the
/// rotations themselves, slerp, of two ~180 deg apart left the range on the way). Prototype: `blendJ`.
Quat blendJoint(const rig::Bone& bone, Quat a, Quat b, double t);

/// A limb's end target from its root, softly within reach (`length` the limb's): from `lo` of it on, the
/// distance beyond eases toward `hi` (the speed's slope kept) - a hard clamp stopped the wrist dead as its
/// target went out of reach - and, given `floor` and `band` (shares of `length`), no nearer than `floor`:
/// from `floor + band` in, the distance eases toward it. Prototype: `withinReach`.
Vec3 withinReach(Vec3 root, Vec3 target, double length, double lo, double hi,
                 const std::array<double, 2>* nearest = nullptr);

class SlopeFrame {
public:
    SlopeFrame(const Body& body, const Tuning& tuning, SlopeState& state, const SlopeInput& input);
    SlopeResult run();

private:
    // ---- the surface (slope.cpp)
    std::optional<double> surfaceSample(double k);
    std::optional<double> surfaceAt(double xx);
    double smoothed(double xx);
    double angleAt(double xx);
    struct Frame {
        Vec3 along;
        Vec3 normal;
    };
    Frame frameOf(double angleDeg) const;
    double aheadOf(double from, double span) const;

    // ---- the set-up and the trunk (slope.cpp)
    void rhythm();
    void trunk();
    void armsSwing();
    void pelvisPlace();
    void placeRoot();
    double hipShare(double angleDeg) const;
    struct Hips {
        Vec3 foot; // the place on the smoothed surface they are off
        Vec3 at;
    };
    Hips hipsOver(double xx, double angleDeg, const Frame& frame);
    Vec3 rootAt(double liftCm) const;
    double softMax(double a, double b, double k) const;

    // ---- the feet (slopeFeet.cpp)
    void feetSetUp();
    Vec3 ankleOf(Quat foot, Vec3 tip) const;
    double toeBend(Side s) const;
    Vec3 tipInFoot(Side s) const;
    Vec3 tipOfSide(Side s, Quat foot, Vec3 ankle) const;
    Vec3 ankleOfSide(Side s, Quat foot, Vec3 tip) const;
    std::optional<Vec3> ankleOffset(Side s);
    Quat pitchRotation(double pitchDeg) const;
    double pitchAt(double a) const;
    Vec3 kneePoleFor(Vec3 hip, Vec3 ankle) const;
    int legAt(Vec3 hip, Vec3 tip, Quat foot, bool swing) const;
    SlopeRoom room(Vec3 hip, Vec3 base, double a, const Frame& fr) const;
    Vec3 softReach0(Vec3 hip, Vec3 ankle) const;
    Vec3 softReach(Vec3 hip, Vec3 ankle) const;
    Vec3 poleOf(Side s, Vec3 hip, Vec3 ankle) const;
    SlopeLeg legTo(Side s, Vec3 tip, double pitch0, bool planted);
    struct Target {
        Vec3 tip;
        double pitch = 0;
    };
    Target target(Side s, double phaseLeft);
    double farther(double from, double distance);
    void footsteps();
    double runArms() const;
    // An arm's swing: the shoulder's mean flexion and amplitude, the elbow's, and how far out it is held,
    // deg.
    struct ArmSwing {
        double mean = 0;
        double amp = 0;
        double elbow = 0;
        double elbowAmp = 0;
        double out = 0;
    };
    ArmSwing levelArm(Side s, double speed) const;
    double swingShare(double u) const;
    Vec3 swingAt(const SlopeFoot& f, double u, double p);
    double legs();
    void legsStage();

    // ---- the hands and the arms (slopeArms.cpp)
    void armsStage();
    SlopeResult finish();
    void handSteps(SlopeHand& hand, double handPhase, Vec3 shoulder, double outSide,
                   FunctionRef<Vec3(Vec3)> wristOf, double armLength);
    void stabArm();
    void leftArm(FunctionRef<Vec3(Vec3)> wristOf);
    void armsRate();
    void props();

    const Body& body_;
    const Tuning& tuning_;
    const Tuning::Slope& C;
    SlopeState& st;
    const SlopeInput& in;
    const double S;
    const double dt;
    const double x;
    const double y;
    const double yaw;
    const double side;
    SolveOptions fo{};
    std::array<rig::JointParams, rig::maxBones> base{};

    std::unordered_map<double, std::optional<double>> cache;
    double ang = 0;
    double aP = 0;
    Vec3 tU{};
    Vec3 nU{};
    Vec3 B{};
    Hips hips{}; // `hipsOver` the box's middle
    double v = 0;
    double mv = 0;
    double Lc = 0;
    double duty = 0;
    double kA = 0;
    double Dst = 0;
    double phi = 0;
    double haste = 0; // 0 a steady climb's speed .. 1 a run's
    double kE = 1;
    double sagSum = 0;
    double latSum = 0;
    double twSum = 0;

    Pose pose{};
    Solved r{};
    Solved templateSolved{};
    double tplRootZ = 0;
    Quat Rw{};
    double hip0 = 0;
    double h = 0;
    double bob = 0;
    double shiftZ = 0;
    double carryK = 0;
    double gk = 0;

    // the legs
    double legLen = 0;
    double Tl = 0;
    double Sl = 0;
    Vec3 fwP{};
    Vec3 dnP{};
    Vec3 fwdW{};
    Vec3 upW{};
    double dfLim = 0;
    double pfLim = 0;
    double dIn = 0;
    double swR = 0;
    Vec3 D{};
    double swingLift = 0;
    std::array<SlopeLeg, 2> feetOut{};
    std::array<bool, 2> hasFeetOut{};
    bool released = false;

    // the arms
    double kArm = 0;
    double kStab = 0;
    double outR = 1;
    Vec3 gd{};
    std::array<Quat, 6>
        qSw{}; ///< The swing's arm bones: upper arm, forearm, hand of the right arm, then the left.
    bool palmFree = false;
};

} // namespace prkos::biped::detail
