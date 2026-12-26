#include "workbench/playground.hpp"

#include "play/strikeClock.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace puppetworks {
namespace {
namespace pl = prkos::platformer;
namespace in = prkos::input;
using prkos::math::Vec2;

constexpr double perMetre = pl::unitsPerMetre;
constexpr double degrees = std::numbers::pi / 180;

// The hill, metres: where it starts, how high it is, its slopes and its top.
constexpr double hillStart = 24;
constexpr double hillHeight = 2.5;
constexpr double hillTop = 3;
const double upRun = hillHeight / std::tan(50 * degrees);
const double downRun = hillHeight / std::tan(40 * degrees);
constexpr double courseLeft = -12;
constexpr double courseRight = 60;

/// The hill's height above the floor at x, metres.
double hillAt(double x) {
    const double a = hillStart, b = a + upRun, c = b + hillTop, d = c + downRun;
    if (x <= a || x >= d) {
        return 0;
    }
    if (x < b) {
        return hillHeight * (x - a) / upRun;
    }
    if (x <= c) {
        return hillHeight;
    }
    return hillHeight * (d - x) / downRun;
}

} // namespace

double Course::topAt(double x) const {
    return -hillAt(x / perMetre) * perMetre;
}

std::vector<Vec2> Course::outlineMetres() const {
    const double a = hillStart, b = a + upRun, c = b + hillTop, d = c + downRun;
    return {{courseLeft, 0}, {a, 0}, {b, -hillHeight}, {c, -hillHeight}, {d, 0}, {courseRight, 0}};
}

PlayActions::PlayActions()
    : left(set.add("left")), right(set.add("right")), jump(set.add("jump")), up(set.add("up")),
      down(set.add("down")), walk(set.add("walk")), aerial(set.add("aerial")), swing(set.add("swing")),
      respawn(set.add("respawn")) {}

Playground::Playground()
    : controls_(actions_.set), rig_(prkos::biped::defaultBodySpec()),
      level_{course_, {courseLeft * perMetre, -12 * perMetre, courseRight * perMetre, 6 * perMetre}},
      animator_(rig_, {motion_, swing_, style_, look_}) {
    using in::Key;
    using in::Source;
    in::Bindings& b = controls_.bindings;
    for (const Key k : {Key::Left, Key::A}) {
        b.bind(actions_.left, Source::key(k));
    }
    for (const Key k : {Key::Right, Key::D}) {
        b.bind(actions_.right, Source::key(k));
    }
    for (const Key k : {Key::Space, Key::Z, Key::K}) {
        b.bind(actions_.jump, Source::key(k));
    }
    for (const Key k : {Key::Up, Key::W}) {
        b.bind(actions_.up, Source::key(k));
    }
    for (const Key k : {Key::Down, Key::S}) {
        b.bind(actions_.down, Source::key(k));
    }
    for (const Key k : {Key::LeftShift, Key::RightShift}) {
        b.bind(actions_.walk, Source::key(k));
    }
    b.bind(actions_.aerial, Source::key(Key::C));
    for (const Key k : {Key::J, Key::X}) {
        b.bind(actions_.swing, Source::key(k));
    }
    b.bind(actions_.respawn, Source::key(Key::R));
    b.bind(actions_.left, Source::axis(in::GamepadAxis::LeftX, -1));
    b.bind(actions_.right, Source::axis(in::GamepadAxis::LeftX, +1));
    b.bind(actions_.up, Source::axis(in::GamepadAxis::LeftY, -1));
    b.bind(actions_.down, Source::axis(in::GamepadAxis::LeftY, +1));
    b.bind(actions_.jump, Source::button(in::GamepadButton::South));
    b.bind(actions_.swing, Source::button(in::GamepadButton::West));
    b.bind(actions_.aerial, Source::button(in::GamepadButton::East));
}

in::ActionScript Playground::demo() const {
    in::ActionScript script;
    // Run right, jump and double-jump over the floor, run on up the hill and over it.
    script.hold(actions_.right, 0.2, 7.8);
    script.hold(actions_.jump, 0.9, 0.35);
    script.hold(actions_.jump, 1.45, 0.3);
    return script;
}

void Playground::respawn(const pl::Model& model) {
    body_ = {};
    pl::place(body_, model.params, level_, {0, 0});
    loop_.reset(body_);
    frame_ = nullptr;
}

const prkos::animator::Frame& Playground::advance(double frameSeconds, const in::ActionFrame& a,
                                                  const pl::Model& model) {
    if (a.pressed(actions_.respawn)) {
        respawn(model);
    }
    const double seconds = std::clamp(frameSeconds, 0.0, 0.05);
    strike_.seconds += seconds;
    strike_.striking = strike_.striking && strike_.seconds < strike_.endSeconds;
    if (a.pressed(actions_.swing) && !strike_.striking) {
        const seedAndSprocket::play::SwingSettings times;
        using Clock = seedAndSprocket::play::StrikeClock;
        constexpr double step = pl::fixedStepSeconds;
        strike_ = {.number = strike_.number + 1,
                   .striking = true,
                   .loadSeconds = Clock::readyAt(times, step),
                   .contactSeconds = Clock::contactAt(times, step),
                   .endSeconds = Clock::endAt(times, step)};
    }
    const bool swinging = strike_.striking;
    const double axis = a.axis(actions_.left, actions_.right);
    pl::Intent intent;
    intent.move = axis > 0.3 ? 1 : axis < -0.3 ? -1 : 0;
    intent.walk = a.held(actions_.walk);
    // Up and down aim the bat in a swing; without one up jumps, and down does nothing.
    intent.jumpHeld = a.held(actions_.jump) || (!swinging && a.held(actions_.up));
    intent.jumpPressed = a.pressed(actions_.jump) || (!swinging && a.pressed(actions_.up));
    intent.aerialPressed = a.pressed(actions_.aerial);
    intent_ = intent;

    prkos::animator::Overlay overlay;
    overlay.styleLevel = styleLevel;
    overlay.swing.cue = strike_;
    const auto& aim = swing_.aim;
    const int vertical = (a.held(actions_.down) ? 1 : 0) - (a.held(actions_.up) ? 1 : 0);
    const bool sideways = intent.move != 0;
    overlay.swing.aim = vertical < 0   ? (sideways ? aim.fwdUp : aim.up)
                        : vertical > 0 ? (sideways         ? aim.fwdDown
                                          : body_.onGround ? aim.groundDown
                                                           : aim.down)
                                       : aim.fwd;
    frame_ = &loop_.advance(body_, animator_, level_, model, seconds, intent, overlay);
    return *frame_;
}

} // namespace puppetworks
