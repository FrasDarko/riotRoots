#include "workbench/layerBench.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace puppetworks {
namespace biped = prkos::biped;
using prkos::layers::State;

std::span<const State> LayerBench::states() {
    static constexpr std::array all{State::Idle,      State::Run,   State::Wall,    State::Rise,
                                    State::Middle,    State::Reach, State::PushOff, State::Leap,
                                    State::Cartwheel, State::Tuck,  State::Roll,    State::Landing};
    return all;
}

bool LayerBench::turnsOver(State state) {
    return state == State::Cartwheel || state == State::Tuck || state == State::Roll;
}

LayerBench::LayerBench(const prkos::layers::Animation& animation)
    : animation_(&animation), composer_(bench_.body(), animation) {
    composer_.measure(&costs_);
    compose(0);
}

std::optional<double> LayerBench::wallX() const {
    constexpr double halfWidth = 9; // (of her box, as `biped::wall` has it without a level)
    return controls.state == State::Wall ? std::optional(controls.left ? halfWidth : -halfWidth)
                                         : std::nullopt;
}

/// She faces away from the wall and holds it behind her.
void LayerBench::slide(double seconds) {
    const RigControls& look = bench_.controls;
    const auto stand = biped::namedPose("stand");
    const biped::Pose pose = biped::bracedSlide(body(), slide_.state,
                                                {.side = controls.left ? 1. : -1.,
                                                 .dtSeconds = seconds,
                                                 .yawDeg = look.facingDeg,
                                                 .cheat = look.cheat,
                                                 .base = stand});
    const biped::Pose styled = biped::applyStyle(body(), bench_.tuning(), {}, slide_.style, pose, seconds,
                                                 {.level = look.style, .base = stand, .cheat = look.cheat});
    slide_.solved = biped::solve(body(), styled, bench_.solveOptions());
    const biped::Solved planted = biped::solve(body(), pose, bench_.solveOptions());
    const biped::Side side = slide_.state.params.arm;
    slide_.support = {};
    slide_.support.arms[biped::index(side)] = {{planted.bones[biped::sided(biped::UpperarmR, side)],
                                                planted.bones[biped::sided(biped::ForearmR, side)],
                                                planted.bones[biped::sided(biped::HandR, side)]},
                                               false};
}

double LayerBench::cycleUnits() const {
    return prkos::biped::gaitCycle(body(), bench_.tuning(), controls.speedMs).lengthCm * body().unitsPerCm();
}

/// How much of a leap's half turn she has made: none in a strike, as in the game.
double LayerBench::leapTurned() const {
    return controls.state == State::Leap && !controls.strikes ? prkos::layers::leapTurn(controls.leap) : 0;
}

void LayerBench::compose(double seconds) {
    const RigMode mode = controls.state == State::Run ? RigMode::Gait : RigMode::Idle;
    bench_.controls.speedMs = controls.speedMs;
    if (bench_.mode() != mode) {
        bench_.setMode(mode);
    }
    if (const double facing = controls.left ? -180 : 0; bench_.controls.facingDeg != facing) {
        bench_.setFacing(facing);
    }
    bench_.frame(seconds);
    const bool slides = controls.state == State::Wall;
    if (slides) {
        slide(seconds);
    } else {
        slide_ = {};
    }
    const prkos::layers::FacingRules& facing = animation_->facing;
    if (const double aside = asideOf(facing, controls.state); controls.playing && seconds > 0) {
        aside_.step(facing.asideDegPerSecond, aside, seconds);
    } else {
        aside_.reset(aside);
    }
    std::optional<prkos::layers::Strike> strike;
    if (constexpr double endsMs = 200; controls.strikes && controls.strikeMs < endsMs) {
        strike = {.number = strikes_,
                  .seconds = controls.strikeMs / 1000,
                  .aim = controls.aim,
                  .side = controls.left ? -1 : 1};
    }
    prkos::animator::Frame::Support support = slide_.support;
    if (!slides) {
        support.feetStand = bench_.feetStand();
    }
    // (as in play, where her box rests a hair over the ground her feet stand on)
    constexpr double restsAbove = 1. / 12;
    const bool stands = !slides && !inAir(controls.state);
    const double leapt = leapTurned();
    const auto level = [](double, double) { return 0.; };
    solved_ =
        &composer_.compose({.generated = slides ? slide_.solved : bench_.solved(),
                            .state = controls.state,
                            .risePerJump = controls.risePerJump,
                            .leap = {.turned = leapt,
                                     .wall = controls.left ? -1 : 1,
                                     .other = controls.leapsOther,
                                     .betweenWalls = controls.betweenWalls},
                            .alongPerRun = controls.alongPerRun,
                            .box = {bench_.walkedX(), stands ? -restsAbove : 0},
                            .yawDeg = bench_.controls.facingDeg + (controls.left ? 180 : -180) * leapt,
                            .asideDeg = aside_.yawDeg(),
                            .generatedAsideDeg = bench_.controls.cheat.pelvis,
                            .spinDeg = controls.left ? -controls.spinDeg : controls.spinDeg,
                            .turning = controls.spinDeg != 0,
                            .outOfFall = controls.state == State::Roll,
                            .landsIn = slides || inAir(controls.state) ? std::nullopt : std::optional(0.),
                            .ground = stands ? std::optional<biped::GroundQuery>(level) : std::nullopt,
                            .support = support,
                            .strike = strike,
                            .seconds = seconds});
}

int LayerBench::batSide() const {
    return composer_.batSide();
}

void LayerBench::frame(double seconds) {
    const auto asShown = [&] {
        Held now{controls, *animation_};
        now.controls.playing = false;
        return now;
    };
    if (!controls.playing) {
        if (const Held now = asShown(); held_ != now) {
            hold();
            held_ = now;
        }
        return;
    }
    if (controls.strikes) {
        controls.strikeMs += seconds * 1000;
        if (controls.strikeMs > lastMs) {
            controls.strikeMs = firstMs;
            ++strikes_;
        }
    }
    compose(seconds);
    if (turnsOver(controls.state)) {
        controls.spinDeg = std::fmod(controls.spinDeg + spinDegPerSecond * seconds, 360.);
    }
    if (controls.state == State::Leap && !controls.strikes) {
        controls.leap += seconds / leapSeconds;
        if (controls.leap >= 1) { // (and onto the one across: she faces it already)
            controls.leap = std::fmod(controls.leap, 1.);
            controls.leapsOther = !controls.leapsOther;
            controls.left = !controls.left;
        }
    }
    if (controls.state == State::Run) {
        const double cycles = std::abs(bench_.walkedX()) / cycleUnits();
        controls.runPhase = cycles - std::floor(cycles);
    }
    held_ = asShown(); // (pausing changes nothing)
}

void LayerBench::anew() {
    bench_ = RigBench();
    slide_ = {};
    composer_.reset();
}

void LayerBench::hold() {
    const LayerControls wanted = controls;
    if (controls.state == State::Run) {
        setRunPhase(controls.runPhase);
    } else {
        anew();
        controls.strikes = false;
        compose(0);
    }
    controls = wanted;
    if (!controls.strikes) {
        return;
    }
    // From the press, step by step: the arm is where the steps before have brought it.
    ++strikes_;
    constexpr double stepMs = 1000. / 120;
    const int steps = std::max(0, int(std::lround((wanted.strikeMs - firstMs) / stepMs)));
    for (int i = steps; i >= 0; --i) {
        controls.strikeMs = wanted.strikeMs - i * stepMs;
        compose(stepMs / 1000);
    }
    controls = wanted;
}

void LayerBench::setRunPhase(double phase) {
    controls.playing = false;
    controls.state = State::Run;
    controls.runPhase = phase;
    // The generator goes by the distance: from a start of its own, over a few strides, to the phase.
    constexpr double step = 1. / 120;
    constexpr int stridesBefore = 3;
    anew();
    const double seconds =
        (stridesBefore + phase) * cycleUnits() / (controls.speedMs * 100 * body().unitsPerCm());
    const int steps = std::max(1, int(std::lround(seconds / step)));
    const bool strikes = std::exchange(controls.strikes, false);
    for (int i = 0; i < steps; ++i) {
        compose(seconds / steps);
    }
    controls.strikes = strikes;
}
} // namespace puppetworks
