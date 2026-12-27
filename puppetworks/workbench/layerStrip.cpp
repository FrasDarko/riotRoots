#include "workbench/layerStrip.hpp"

#include <algorithm>
#include <cmath>

namespace puppetworks {
using prkos::layers::State;
namespace {
constexpr double strikeSeconds = -LayerBench::firstMs / 1000 / LayerStrip::contactPicture;
constexpr double flightSeconds = .72; ///< Of a jump up and down again,
constexpr double stillSeconds = 1.2;  ///< and of a state in which only the breath goes.
} // namespace

LayerStrip::LayerStrip(const prkos::layers::Animation& animation, const LayerControls& shown)
    : animation_(&animation), bench_(animation) {
    LayerControls& c = bench_.controls;
    c = shown;
    c.playing = true;
    const bool turns = LayerBench::turnsOver(c.state);
    if (c.strikes) {
        c.strikeMs = LayerBench::firstMs;
        if (turns) {
            const double before = LayerBench::spinDegPerSecond * LayerBench::firstMs / 1000;
            c.spinDeg = std::fmod(c.spinDeg + before + 360, 360.);
        }
    } else if (turns) {
        c.spinDeg = 0;
    } else if (c.state == State::Leap) {
        c.leap = 0;
    } else if (c.state == State::Run) {
        bench_.setRunPhase(0);
        return;
    } else if (c.state == State::Rise || c.state == State::Middle || c.state == State::Reach) {
        flies_ = true;
        setFlight();
    }
    bench_.frame(0);
}

void LayerStrip::setFlight() {
    LayerControls& c = bench_.controls;
    const prkos::layers::AirRules& air = animation_->air;
    c.risePerJump = 1 - 2. * picture_ / (pictures - 1);
    c.state = c.risePerJump > air.riseAbove    ? State::Rise
              : c.risePerJump < air.reachBelow ? State::Reach
                                               : State::Middle;
}

void LayerStrip::play(double seconds) {
    constexpr double longest = 1. / 120;
    const int steps = std::max(1, int(std::ceil(seconds / longest - 1e-9)));
    for (int i = 0; i < steps; ++i) {
        bench_.frame(seconds / steps);
    }
}

bool LayerStrip::next() {
    if (picture_ + 1 >= pictures) {
        return false;
    }
    ++picture_;
    const LayerControls& c = bench_.controls;
    if (c.strikes) {
        play(strikeSeconds);
    } else if (c.state == State::Run) {
        bench_.setRunPhase(double(picture_) / pictures);
    } else if (LayerBench::turnsOver(c.state)) {
        play(360 / LayerBench::spinDegPerSecond / pictures);
    } else if (c.state == State::Leap) { // (the last picture just before the wall)
        play(.99 * LayerBench::leapSeconds / (pictures - 1));
    } else if (flies_) {
        setFlight();
        play(flightSeconds / (pictures - 1));
    } else {
        play(stillSeconds / pictures);
    }
    return true;
}

} // namespace puppetworks
