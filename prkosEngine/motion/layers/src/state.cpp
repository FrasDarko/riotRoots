#include "prkos/motion/layers/state.hpp"

#include <algorithm>
#include <array>

namespace prkos::layers {
std::string_view labelOf(State state) {
    constexpr std::array<std::string_view, stateCount> names{
        "Standing",     "Running",    "On a slope",  "Sliding down a wall", "Rolling",
        "Landing",      "Off a wall", "Onto a wall", "Cartwheel",           "Salto",
        "Hopping over", "Going up",   "At the top",  "Coming down",         "Pulling up"};
    return names[static_cast<std::size_t>(state)];
}

State stateOf(const AirRules& rules, const StateInput& in) {
    using animator::Move;
    if (in.ledge) {
        return State::Ledge;
    }
    if (in.rollsOut && in.onGround) {
        return State::Roll;
    }
    switch (in.move) {
    case Move::Idle:
        return State::Idle;
    case Move::Gait:
        return State::Run;
    case Move::Climb:
    case Move::Slide:
        return State::Slope;
    case Move::Wall:
        return State::Wall;
    case Move::Roll:
        return State::Roll;
    case Move::Cartwheel:
    case Move::Air:
        break;
    }
    if (in.over) {
        return State::Over;
    }
    if (in.onGround) {
        return State::Landing;
    }
    if (in.turning) {
        return in.tucked ? State::Tuck : State::Cartwheel;
    }
    if (in.leaping) {
        return State::Leap;
    }
    if (in.sincePushOff < rules.pushOffSeconds) {
        return State::PushOff;
    }
    // (a little further to come back than to go: a speed that hovers there does not flicker)
    constexpr double margin = .03;
    if (in.risePerJump > rules.riseAbove + (in.before == State::Rise ? -margin : 0)) {
        return State::Rise;
    }
    return in.risePerJump < rules.reachBelow + (in.before == State::Reach ? margin : 0) ? State::Reach
                                                                                        : State::Middle;
}

double through(const AirRules& rules, State state, double rise) {
    const auto share = [&](double from, double to) {
        return std::clamp((from - rise) / (from - to), 0., 1.);
    };
    switch (state) {
    case State::Rise:
        return share(1, rules.riseAbove);
    case State::Middle:
        return share(rules.riseAbove, rules.reachBelow);
    default:
        return 0;
    }
}
} // namespace prkos::layers
