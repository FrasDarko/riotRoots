#include "workbench/layerBench.hpp"

#include <array>
#include <cmath>

namespace puppetworks {
using prkos::layers::State;

std::span<const State> LayerBench::states() {
    static constexpr std::array<State, 10> all{State::Idle,  State::Run,     State::Rise,      State::Middle,
                                               State::Reach, State::PushOff, State::Cartwheel, State::Tuck,
                                               State::Roll,  State::Landing};
    return all;
}

bool LayerBench::turnsOver(State state) {
    return state == State::Cartwheel || state == State::Tuck || state == State::Roll;
}

LayerBench::LayerBench(const prkos::layers::Animation& animation)
    : animation_(&animation), composer_(bench_.body(), animation) {
    compose(0);
}

double LayerBench::cycleUnits() const {
    return prkos::biped::gaitCycle(body(), bench_.tuning(), controls.speedMs).lengthCm * body().unitsPerCm();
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
    bench_.controls.rate = 1;
    bench_.frame(seconds);
    solved_ = &composer_.compose({.generated = bench_.solved(),
                                  .state = controls.state,
                                  .risePerJump = controls.risePerJump,
                                  .box = {bench_.walkedX(), 0},
                                  .yawDeg = bench_.controls.facingDeg,
                                  .spinDeg = controls.left ? -controls.spinDeg : controls.spinDeg,
                                  .turning = controls.spinDeg != 0,
                                  .landsIn = inAir(controls.state) ? std::nullopt : std::optional(0.),
                                  .seconds = seconds});
}

void LayerBench::frame(double seconds) {
    compose(controls.playing ? seconds * controls.rate : 0);
    if (turnsOver(controls.state) && controls.playing) {
        constexpr double degPerSecond = 540; // (a jump at a run)
        controls.spinDeg = std::fmod(controls.spinDeg + degPerSecond * seconds * controls.rate, 360.);
    }
    if (controls.state == State::Run && controls.playing) {
        const double cycles = std::abs(bench_.walkedX()) / cycleUnits();
        controls.runPhase = cycles - std::floor(cycles);
    }
}

void LayerBench::setRunPhase(double phase) {
    controls.playing = false;
    controls.state = State::Run;
    controls.runPhase = phase;
    // The generator goes by the distance: from a start of its own, over a few strides, to the phase.
    constexpr double step = 1. / 120;
    constexpr int stridesBefore = 3;
    bench_ = RigBench();
    composer_ = prkos::layers::Composer(bench_.body(), *animation_);
    const double seconds =
        (stridesBefore + phase) * cycleUnits() / (controls.speedMs * 100 * body().unitsPerCm());
    const int steps = std::max(1, int(std::lround(seconds / step)));
    for (int i = 0; i < steps; ++i) {
        compose(seconds / steps);
    }
}
} // namespace puppetworks
