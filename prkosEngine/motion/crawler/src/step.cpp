#include "stepper.hpp"

#include "prkos/math/easing.hpp"
#include "prkos/math/twoBone.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::crawler {

using namespace detail;

const Pose& step(const Rig& rig, State& state, const StepInput& input) {
    const double dt = math::clamp(input.dtSeconds, 0, 0.05);
    if (!state.placed) {
        resetState(rig, state, input);
    }
    if (dt <= 0 && state.hasPose) {
        return state.pose;
    }
    Stepper(rig, state, input, dt).run();
    return state.pose;
}

namespace detail {

void resetState(const Rig& rig, State& st, const StepInput& input) {
    const double a = st.startRollRad;
    const Vec3 pos{st.startCentre.x, st.startCentre.y, 0};
    const Quat R = bodyRotation(a);
    const BodyFrame frame = bodyFrame(a);

    // The motion starts anew. What is not named here is kept: the way it goes, the steering's memory of
    // "let go", the posture's filters, the last pose.
    st.placed = true;
    st.centre = st.startCentre;
    st.fitVelocity = {};
    st.driveVelocity = {};
    st.fallVelocity = {};
    st.jump.reset();
    st.height = {};
    st.roll = {a, 0};
    st.rollTarget = a;
    st.swayAlong = {};
    st.swayDepth = {};
    st.facing = {st.direction < 0 ? -180.0 : 0.0, 0};
    resetGaze(st);
    st.offSupportSeconds = 0;
    st.air = false;
    st.phase = 0;
    st.keySpeed = 0;
    st.keyAcceleration = 0;
    st.timeSeconds = 0;
    st.gearTurns = 0;
    st.gearRate = 0;
    st.lastPosition.reset();
    st.steer = {};
    st.latch.reset();
    st.noGripSeconds = 0;
    st.terrainSpeed = 0;
    st.striding = false;
    st.running = false;
    st.contacts.count = 0;
    st.inertia = {};
    st.anticipation = 0;

    // Each foot on the level nearest to its neutral place; none in reach: in the air, reaching out.
    for (std::size_t i = 0; i < legCount; ++i) {
        const LegRig& leg = rig.legs[i];
        const Vec3 w = toWorld(pos, R, leg.neutral);
        const FootholdQuery query{input.projection.project(w),
                                  input.projection.project(toWorld(pos, R, leg.hip)),
                                  frame.up,
                                  legDepth(leg),
                                  {frame.forward.x * leg.forward, frame.forward.y * leg.forward},
                                  std::nullopt};
        const std::optional<Foothold> fh = findFoothold(rig, input.level, input.clingDeg, query);
        FootState foot;
        if (fh) {
            foot.mode = FootMode::Stance;
            foot.contact = fh->point;
            foot.position = input.projection.lift(fh->point, w.z);
            foot.surfaceNormal = fh->normal;
            foot.ankleNormal = fh->normal;
            foot.grip = 1;
            foot.supportWeight = 1;
        } else {
            foot.mode = FootMode::Air;
            foot.contact = input.projection.project(w);
            foot.position = w;
            foot.surfaceNormal = frame.up;
            foot.ankleNormal = frame.up;
            foot.grip = 0.8;
            foot.supportWeight = 0;
            foot.airFromModel = leg.neutral;
            foot.airSeconds = 0;
            foot.probing = true;
            foot.dragged = false;
        }
        st.feet[i] = foot;
    }
}

Stepper::Stepper(const Rig& rig, State& state, const StepInput& input, double dt)
    : rig_(rig), st_(state), inp_(input), solid_(input.level), gait_(rig.tuning.gait), body_(rig.tuning.body),
      drive_(rig.tuning.drive), wayTuning_(rig.tuning.way), dt_(dt) {
    st_.timeSeconds += dt_;
    springRate_ = std::sqrt(body_.referenceMassKg / rig.massKg) / std::sqrt(rig.size);
    accel_ = input.acceleration * body_.referenceMassKg / rig.massKg;
    brake_ = drive_.brake * accel_;
    speed_ = input.speed;
    for (std::size_t i = 0; i < legCount; ++i) {
        legDepth_[i] = -rig.legs[i].neutral.z * unitsPerCm;
    }
    gaitOptions_ = {input.swingSeconds, input.stepShare};
    st_.noGripSeconds = std::max(0.0, st_.noGripSeconds - dt_);
    const BodyFrame frame = bodyFrame(st_.roll.x);
    up0_ = frame.up;
    forward0_ = frame.forward;
}

void Stepper::run() {
    takeSteering();
    if (inp_.jumpHeight > 0 || st_.jump) {
        tryJump();
    }
    const bool wasStriding = st_.striding;
    checkGround();
    if (wasStriding && !st_.striding) {
        // Rebase a swing in progress on the position it has actually reached before
        // the grip planner starts fitting it around a corner.
        for (auto& f : st_.feet) {
            if (f.mode == FootMode::Swing && f.stride) {
                f.swingFrom = f.position;
                f.swingSeconds = std::max(gait_.minSwingSeconds, (1 - f.swingProgress) * f.swingSeconds);
                f.swingProgress = 0;
                f.aimFiltered = f.swingTo;
                f.stride.reset();
                f.lift.reset();
            }
        }
    }
    drive();
    holdOn();
    moveBody();
    settleBody();
    runClock();
    if (st_.striding && !st_.air) {
        strideFeet();
    } else {
        moveFeet();
    }
    if (st_.jump && !st_.air) {
        gatherFeet();
    }
    curlClaws();
    solveLegs();
}

// The legs to the ankles, in the body's frame: the hip's yaw, then the femur and the tibia in the leg's
// plane, knee up (away from the surface); the ankle over the foot's contact. Then the pose.
void Stepper::solveLegs() {
    Pose& pose = st_.pose;
    for (std::size_t i = 0; i < legCount; ++i) {
        const LegRig& leg = rig_.legs[i];
        FootState& F = st_.feet[i];
        const Vec3 fm = toModel(position_, rotation_, ankleOver(F.position, F.ankleNormal));
        const Vec3 h = leg.hip;
        const double dx = fm.x - h.x;
        const double dz = fm.z - h.z;
        const double rH = std::hypot(dx, dz);
        // A foot near under the hip keeps the leg's own direction, not a spin of the yaw.
        const double w = math::smoothstep((rH - 0.5 * rig_.coxaCm) / (1.5 * rig_.coxaCm + 1e-6));
        double ux = math::lerp(leg.direction.x, rH > 1e-6 ? dx / rH : leg.direction.x, w);
        double uz = math::lerp(leg.direction.z, rH > 1e-6 ? dz / rH : leg.direction.z, w);
        const double length = std::hypot(ux, uz);
        const double ul = length != 0 ? length : 1;
        ux /= ul;
        uz /= ul;
        const Vec3 base{h.x + ux * rig_.coxaCm, h.y, h.z + uz * rig_.coxaCm};
        const double Dmin = std::abs(rig_.femurCm - rig_.tibiaCm) + 1;
        const double Dmax = (rig_.femurCm + rig_.tibiaCm) * 0.999;

        // The femur and the tibia: the two-bone reach, the knee bent up in the leg's plane. Its pole is
        // the reach turned 90 degrees up there, so the knee stays on the outer side as the foot passes
        // under the hip. The leg comes to its limits softly: lifting a foot off a ceiling past the leg's
        // length straightened it at once, and the knee came back in a frame.
        const double r = ux * (fm.x - base.x) + uz * (fm.z - base.z);
        const double dy = fm.y - base.y;
        math::TwoBoneLimits limits;
        limits.shortest = Dmin;
        limits.longest = Dmax;
        // On a running stance the contact is locked. The stride lifts the foot before full extension.
        limits.softBand = drive_.adaptiveGait && F.mode == FootMode::Stance ? 0 : gait_.softCm * rig_.size;
        limits.poleIfNone = Vec3{ux, 0, uz};
        const math::TwoBoneReach ik =
            math::reachTwoBone(base, fm, rig_.femurCm, rig_.tibiaCm, {-dy * ux, r, -dy * uz}, limits);
        const double D = ik.distance;
        const Vec3 ankle = toWorld(position_, rotation_, ik.end);
        const Vec3 foot{ankle.x - F.ankleNormal.x * rig_.ankleCm * unitsPerCm,
                        ankle.y - F.ankleNormal.y * rig_.ankleCm * unitsPerCm, ankle.z};
        // Where the foot was put, in the body's frame: a foot let go in the air starts from there.
        F.drawnModel = toModel(position_, rotation_, foot);

        LegPose& out = pose.legs[i];
        out.hip = toWorld(position_, rotation_, h);
        out.base = toWorld(position_, rotation_, base);
        out.knee = toWorld(position_, rotation_, ik.middle);
        out.ankle = ankle;
        out.foot = foot;
        out.grip = F.grip;
        out.contactNormal = F.ankleNormal;
        out.miss = std::max({0.0, D - Dmax, Dmin - D});
        out.mode = F.mode;
        out.swingTarget = F.mode == FootMode::Swing ? std::optional<Vec3>(F.swingTo) : std::nullopt;
    }

    // The way ahead as the feet were aimed by it in this step; with the steering held, in every step.
    if (!st_.striding && !st_.air && steerLength_ != 0) {
        wayAhead();
    }
    pose.position = position_;
    pose.rotation = rotation_;
    pose.pitchRad = drawnRoll_;
    pose.facingDeg = st_.facing.x;
    pose.gearTurns = st_.gearTurns;
    pose.gearRate = st_.gearRate;
    pose.timeSeconds = st_.timeSeconds;
    pose.gait = gp_;
    pose.air = st_.air;
    pose.attached = !st_.air;
    pose.speed = st_.air ? std::hypot(st_.fallVelocity.x, st_.fallVelocity.y) : groundSpeed_;
    pose.seat = toWorld(position_, rotation_, rig_.cradle.centreCm);
    pose.hasWay = hasWay_;
    pose.wayCount = hasWay_ ? way_.count : 0;
    for (std::size_t k = 0; k < pose.wayCount; ++k) {
        pose.way[k] = {way_.points[k].centre, way_.points[k].roll};
    }
    aimEyes();
    st_.hasPose = true;
}

} // namespace detail
} // namespace prkos::crawler
