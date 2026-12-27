#include "play/strikeClock.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace seedAndSprocket::play {
namespace {
/// Times are shown in milliseconds.
constexpr double ms = .001;
const std::array<Slider<SwingSettings>, 18> table = {{
    slider(&SwingSettings::loadSeconds, "loadSeconds", "Gets ready for", 0, 400, 5, ms, "ms"),
    slider(&SwingSettings::opensSeconds, "opensSeconds", "Hits from", 0, 200, 5, ms, "ms"),
    slider(&SwingSettings::contactSeconds, "contactSeconds", "Contact after", 20, 300, 5, ms, "ms"),
    slider(&SwingSettings::closesSeconds, "closesSeconds", "Hits until", 20, 400, 5, ms, "ms"),
    slider(&SwingSettings::remembersSeconds, "remembersSeconds", "Remembers a press from", 0, 500, 5, ms,
           "ms"),
    slider(&SwingSettings::endsSeconds, "endsSeconds", "Swing ends after", 50, 800, 5, ms, "ms"),
    slider(&SwingSettings::aimKeptSeconds, "aimKeptSeconds", "Up or down kept for", 0, 300, 10, ms, "ms"),
    slider(&SwingSettings::zoneAhead, "zoneAhead", "Zone ahead", .2, 3, .01, 1, "× height"),
    slider(&SwingSettings::zoneBehind, "zoneBehind", "Zone behind", 0, 1.5, .01, 1, "× height"),
    slider(&SwingSettings::zoneAside, "zoneAside", "Zone up and down", .1, 2, .01, 1, "× height"),
    slider(&SwingSettings::zoneInFlight, "zoneInFlight", "Zone for one in flight", 1, 3, .05, 1, "×"),
    slider(&SwingSettings::aimDeg, "aimDeg", "Up and down aim", 0, 90, 1, 1, "°"),
    slider(&SwingSettings::carry, "carry", "Takes of her speed", 0, 150, 5, .01, "%"),
    slider(&SwingSettings::seekDeg, "seekDeg", "Goes for another within", 0, 45, 1, 1, "°"),
    slider(&SwingSettings::airSeekDeg, "airSeekDeg", "In the air within", 0, 45, 1, 1, "°"),
    slider(&SwingSettings::seekHeights, "seekHeights", "And as near as", 0, 30, .5, 1, "× height"),
    slider(&SwingSettings::recoil, "recoil", "Pushed back by a hit", 0, 100, 1, .01, "%"),
    slider(&SwingSettings::seedTempo, "seedTempo", "Bat speed for seeds", .5, 2, .05, 1, "×"),
}};

/// The step nearest to a time, the first one not before it, and the last one not after it.
int nearestStep(double at, double seconds) {
    return int(std::lround(at / seconds));
}
int stepFrom(double at, double seconds) {
    return int(std::ceil(at / seconds - 1e-6));
}
int stepUntil(double at, double seconds) {
    return int(std::floor(at / seconds + 1e-6));
}
} // namespace

std::span<const Slider<SwingSettings>> swingSettingsSliders() {
    return table;
}

void StrikeClock::reset() {
    const int number = number_;
    *this = StrikeClock{};
    number_ = number;
}

void StrikeClock::start(int facing) {
    striking_ = true;
    ++number_;
    side_ = facing < 0 ? -1 : 1;
    steps_ = 0;
    remembered_ = false;
}

double StrikeClock::readyAt(const SwingSettings& settings, double seconds) {
    return nearestStep(settings.loadSeconds, seconds) * seconds;
}
double StrikeClock::contactAt(const SwingSettings& settings, double seconds) {
    return readyAt(settings, seconds) + nearestStep(settings.contactSeconds, seconds) * seconds;
}
double StrikeClock::endAt(const SwingSettings& settings, double seconds) {
    return readyAt(settings, seconds) + stepFrom(settings.endsSeconds, seconds) * seconds;
}

int StrikeClock::aim() const {
    const auto counts = [](const Aim& aim) { return aim.held || aim.left > 0; };
    const bool up = counts(up_), down = counts(down_);
    return up && (!down || up_.pressed > down_.pressed) ? 1 : down ? -1 : 0;
}

StrikeClock::Events StrikeClock::step(const SwingSettings& s, const Keys& keys, double seconds) {
    stepSeconds_ = seconds;
    ++clock_;
    const auto follow = [&](Aim& aim, bool held) {
        if (held && !aim.held) {
            aim.pressed = clock_;
        }
        // (let go in this step: a step has gone by when the next one looks)
        aim.left = held ? s.aimKeptSeconds + 1e-6 : std::max(0., aim.left - seconds);
        aim.held = held;
    };
    follow(up_, keys.up);
    follow(down_, keys.down);

    Events events;
    const int ready = nearestStep(s.loadSeconds, seconds);
    if (striking_) {
        ++steps_;
        const bool struck = steps_ - ready >= stepFrom(s.remembersSeconds, seconds);
        remembered_ |= keys.pressed && struck;
        events.contact = steps_ - ready == nearestStep(s.contactSeconds, seconds);
        if (steps_ - ready >= stepFrom(s.endsSeconds, seconds) || (keys.wallJumped && struck)) {
            events.ended = true;
            striking_ = false;
            if (remembered_) {
                start(keys.facing);
                events.started = true;
            }
        }
    } else if (keys.pressed) {
        start(keys.facing);
        events.started = true;
    }
    open_ = striking() && steps_ - ready >= stepFrom(s.opensSeconds, seconds) &&
            steps_ - ready <= stepUntil(s.closesSeconds, seconds);
    arrived_ = striking() && steps_ - ready >= nearestStep(s.contactSeconds, seconds);
    return events;
}

} // namespace seedAndSprocket::play
