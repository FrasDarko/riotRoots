// The poses the generated figures are tried in (figureSkinTests.cpp, figuresProbe.cpp): the batter in her
// bind pose, standing, in a frame of her walk, in her swing and crouched, made by the engine's own
// generators; the Crawler walked over a floor. World units of 4 cm, y down; her feet and its floor at y = 0.
#pragma once
#include "prkos/motion/biped/gait.hpp"
#include "prkos/motion/biped/idle.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/swing.hpp"
#include "prkos/motion/biped/tuning.hpp"
#include "prkos/motion/crawler/crawler.hpp"

#include <array>

namespace figurePoses {
using namespace prkos;

inline const biped::SolveOptions options{.cheat = biped::Cheat{8, 16, 24}};

/// The bind pose (the A-pose) with the right hand let go: the skin as modelled.
inline biped::Solved aPose(const biped::Body& emptyHanded, double x = 0) {
    biped::Pose pose;
    pose.joints[biped::UpperarmR] = pose.joints[biped::UpperarmL] = {0, 45, 0};
    pose.curl = {0.0, 0.0};
    const biped::SolveOptions plain{.cheat = {}, .rhythm = false, .limits = false};
    return biped::solve(emptyHanded, biped::grounded(emptyHanded, pose, x, 0, plain), plain);
}

/// A named pose (biped::namedPose) standing at x, facing yawDeg.
inline biped::Solved standing(const biped::Body& body, const char* name, double x = 0, double yawDeg = 0) {
    biped::Pose pose;
    pose.joints = biped::namedPose(name);
    pose.yawDeg = yawDeg;
    return biped::solve(body, biped::grounded(body, pose, x, 0, options), options);
}

/// Her walk at `speed` units a second, `seconds` after setting off from standing at x.
inline biped::Solved walking(const biped::Body& body, double seconds, double speed, double x = 0) {
    const biped::Tuning tuning;
    const biped::Solved still = standing(body, "stand", x);
    const std::array<math::Vec3, 2> feet{still.bones[biped::ShankR].end, still.bones[biped::ShankL].end};
    biped::GaitState state;
    const double dt = 1.0 / 60;
    biped::Pose pose;
    for (int i = 0; i * dt <= seconds; ++i) {
        const biped::GaitInput input{
            .x = x + speed * dt * i, .vx = speed, .dtSeconds = i == 0 ? 0 : dt, .cheat = options.cheat};
        pose = i == 0 ? biped::gaitStart(body, tuning, state, input, feet)
                      : biped::gait(body, tuning, state, input);
    }
    return biped::solve(body, pose, options);
}

/// Her swing from standing at x: the key held a quarter of a second, then let go; `seconds` after it went
/// down.
inline biped::Solved swinging(const biped::Body& body, double seconds, double x = 0) {
    const biped::Tuning tuning;
    const biped::SwingTuning swing;
    biped::SwingState state(swing);
    biped::Pose base;
    base.joints = biped::namedPose("stand");
    base = biped::grounded(body, base, x, 0, options);
    const double dt = 1.0 / 60;
    biped::Pose pose = base;
    for (int i = 0; i * dt <= seconds; ++i) {
        const biped::SwingInput keys{.held = i * dt < 0.25, .aim = 0, .allowed = true};
        biped::swingUpdate(swing, state, keys, dt);
        pose = biped::swingPose(body, tuning, swing, state, base,
                                {.solve = options, .groundY = 0.0, .dtSeconds = dt});
    }
    return biped::solve(body, pose, options);
}

/// Crouched, standing quietly at x.
inline biped::Solved crouched(const biped::Body& body, double x = 0) {
    const biped::Tuning tuning;
    biped::IdleState state;
    const biped::Pose pose = biped::idle(
        body, tuning, state, {.timeSeconds = 1, .x = x, .y = 0, .cheat = options.cheat, .crouch = 1});
    return biped::solve(body, pose, options);
}

/// The level of the Crawler's walks: solid below y = 0.
struct Floor {
    bool operator()(double, double y) const {
        return y >= 0;
    }
};

/// The Crawler set down on the floor at x and walked `seconds` toward +x (drawn with the oblique rise).
inline crawler::Pose crawled(const crawler::Rig& rig, double seconds, double x = 0, double rise = 0.4) {
    static const Floor floor;
    crawler::State state;
    crawler::place(state, x, -rig.rideHeightCm * 0.25);
    crawler::StepInput input{.level = floor};
    input.steerX = 1;
    input.speed = 75;
    input.gravity = 2200;
    input.maxFallSpeed = 1100;
    input.projection = {.shearX = 0, .shearY = rise};
    crawler::Pose pose = crawler::step(rig, state, input);
    input.dtSeconds = 1.0 / 120;
    for (int i = 0; i < static_cast<int>(seconds * 120); ++i) {
        pose = crawler::step(rig, state, input);
    }
    return pose;
}

} // namespace figurePoses
