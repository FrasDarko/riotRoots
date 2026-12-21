#include "workbench/rigBench.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace puppetworks {
namespace biped = prkos::biped;

RigBench::RigBench() : body_(biped::defaultBodySpec()) {
    stand_ = biped::namedPose("stand");
    joints_ = stand_;
}

void RigBench::setJoint(int bone, int component, double degrees) {
    if (bone < 0 || bone >= prkos::rig::maxBones || component < 0 || component > 2) {
        return;
    }
    prkos::rig::JointParams& p = joints_[std::size_t(bone)];
    (component == 0 ? p.x : component == 1 ? p.y : p.z) = degrees;
    controls.mode = RigMode::Pose;
    changed();
}

void RigBench::loadPose(const std::string& name) {
    joints_ = biped::namedPose(name);
    controls.poseName = name;
    changed();
}

void RigBench::resetJoints() {
    joints_ = {};
    changed();
}

void RigBench::setMode(RigMode mode) {
    controls.mode = mode;
    changed();
}

void RigBench::setSpeed(double metresPerSecond) {
    controls.speedMs = metresPerSecond;
    speedMs_ = metresPerSecond;
    ramp_.reset();
    controls.mode = RigMode::Gait;
    changed();
}

void RigBench::accelerate() {
    speedMs_ = 0.3;
    ramp_ = controls.speedMs;
    controls.mode = RigMode::Gait;
    changed();
}

void RigBench::brake() {
    ramp_ = 0.3;
    controls.mode = RigMode::Gait;
    changed();
}

void RigBench::setFacing(double degrees) {
    turn_.reset();
    controls.facingDeg = degrees;
    changed();
}

void RigBench::turn() {
    turn_ = Turn{controls.facingDeg, controls.facingDeg > -90 ? -180.0 : 0.0, 0};
}

void RigBench::step() {
    controls.playing = false;
    advance(1.0 / 60);
}

void RigBench::frame(double seconds) {
    if (controls.playing && seconds > 0) {
        advance(std::min(seconds, 0.05) * controls.rate);
    }
}

double RigBench::walkVelocity() const {
    return (controls.facingDeg > -90 ? 1 : -1) * speedMs_ * 100 * body_.unitsPerCm();
}

void RigBench::advance(double dt) {
    lastDt_ = dt;
    if (turn_) {
        turn_->seconds += dt;
        const double u = std::min(1.0, turn_->seconds / std::max(0.01, controls.turnSeconds));
        const double s = u * u * (3 - 2 * u);
        controls.facingDeg = turn_->from + (turn_->to - turn_->from) * s;
        if (u >= 1) {
            turn_.reset();
        }
    }
    if (controls.mode == RigMode::Idle) {
        idleSeconds_ += dt;
    }
    if (controls.mode == RigMode::Gait) {
        if (ramp_) {
            const double a = controls.accelerationMs2 * dt;
            speedMs_ = speedMs_ < *ramp_ ? std::min(*ramp_, speedMs_ + a) : std::max(*ramp_, speedMs_ - a);
            if (speedMs_ == *ramp_) {
                ramp_.reset();
            }
        } else {
            speedMs_ = controls.speedMs;
        }
        walkedX_ += walkVelocity() * dt;
    }
    dirty_ = true;
}

biped::SolveOptions RigBench::solveOptions() const {
    return {.cheat = controls.cheat, .rhythm = controls.rhythm, .limits = controls.limits};
}

void RigBench::update() {
    if (!dirty_) {
        return;
    }
    dirty_ = false;
    const biped::SolveOptions options = solveOptions();
    const RigMode mode = controls.mode;
    biped::Pose generated;
    if (mode == RigMode::Gait) {
        generated = biped::gait(body_, tuning_, gaitState_,
                                {.x = walkedX_,
                                 .y = 0,
                                 .vx = walkVelocity(),
                                 .dtSeconds = lastDt_,
                                 .yawDeg = controls.facingDeg,
                                 .cheat = controls.cheat,
                                 .base = stand_,
                                 .styleLevel = styleTuning_.actionLevel(controls.style)});
    } else if (mode == RigMode::Idle) {
        generated = biped::idle(body_, tuning_, idleState_,
                                {.timeSeconds = idleSeconds_,
                                 .base = stand_,
                                 .yawDeg = controls.facingDeg,
                                 .x = 0,
                                 .y = 0,
                                 .exertion = controls.exertion,
                                 .cheat = controls.cheat,
                                 .rhythm = controls.rhythm});
    } else {
        biped::Pose p;
        p.joints = joints_;
        p.yawDeg = controls.facingDeg;
        generated = biped::grounded(body_, p, 0, 0, options);
    }
    const double dt = mode == RigMode::Pose ? 0 : lastDt_;
    const biped::Pose styled = biped::applyStyle(
        body_, tuning_, styleTuning_, styleState_, generated, dt,
        {.level = controls.style, .base = mode == RigMode::Pose ? joints_ : stand_, .cheat = controls.cheat});
    std::optional<prkos::math::Vec3> target;
    if (controls.look) {
        const double perMetre = 100 * body_.unitsPerCm();
        const double ahead = controls.facingDeg > -90 ? 1 : -1;
        target = prkos::math::Vec3{walkedX() + ahead * controls.lookAtM.x * perMetre,
                                   -controls.lookAtM.y * perMetre, 0};
    }
    pose_ = biped::lookAt(body_, lookTuning_, styled, target, controls.look ? 1 : 0, options, lookState_, dt);
    solved_ = biped::solve(body_, pose_, options);
}

const biped::Pose& RigBench::pose() {
    update();
    return pose_;
}

const biped::Solved& RigBench::solved() {
    update();
    return solved_;
}

const std::vector<std::string>& RigBench::status() {
    update();
    std::size_t n = 0;
    const auto line = [&](const char* pattern, auto... values) {
        char text[256];
        std::snprintf(text, sizeof text, pattern, values...);
        if (n == status_.size()) {
            status_.emplace_back();
        }
        status_[n++].assign(text); // the strings' storage is kept from frame to frame
    };
    const char* mode = controls.mode == RigMode::Pose   ? "pose"
                       : controls.mode == RigMode::Idle ? "idle"
                                                        : "walk / run";
    line("Animation %s   facing %d°   style %.2f", mode, int(std::lround(controls.facingDeg)),
         controls.style);
    if (controls.mode == RigMode::Gait) {
        const biped::GaitParams& g = gaitState_.params;
        const char* ramp = !ramp_ ? "" : *ramp_ > speedMs_ ? " (accelerating)" : " (braking)";
        char mix[32] = "";
        if (g.runK > 0 && g.runK < 1) {
            std::snprintf(mix, sizeof mix, " (mix %.2f)", g.runK);
        }
        line("Speed %.1f m/s%s   %s%s", speedMs_, ramp, g.runK > 0.5 ? "run" : "walk", mix);
        line("%.2f steps/s, step %.2f m, stance %.0f %%, lean %.0f°", g.strideHz * 2, g.strideM / 2,
             g.duty * 100, g.leanDeg);
    }
    if (controls.mode == RigMode::Idle) {
        line("t %.1f s, breath %.2f, load %.2f (+ right leg)", idleSeconds_, pose_.breath,
             biped::idleWeight(tuning_.idle.shift, idleSeconds_, 1));
    }
    const double s = solved_.unitsPerCm;
    const double right = solved_.bones[biped::HandR].start.z;
    const double left = solved_.bones[biped::sided(biped::HandR, biped::Side::Left)].start.z;
    line("Bat on the %s side; centre of mass %.0f cm above the feet", right < left ? "near" : "far",
         -solved_.centreOfMass.y / s);
    status_.resize(n);
    return status_;
}

} // namespace puppetworks
