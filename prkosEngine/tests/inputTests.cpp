// Controls (prkos/input): actions read the same whether a key, a pad button, a stick half, or a script
// drives them; edges are reported once; bindings survive a round trip through their text form; and two
// players on different devices do not hear each other.
#include "prkos/input/controls.hpp"

#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace {
using namespace prkos::input;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
bool near(double a, double b) {
    return std::abs(a - b) < 1e-12;
}
} // namespace

int main() try {
    ActionSet actions;
    const ActionId left = actions.add("left");
    const ActionId right = actions.add("right");
    const ActionId jump = actions.add("jump");
    require(actions.count() == 3 && actions.find("jump") == jump && !actions.find("fly"),
            "actions are found by name");
    bool duplicate = false;
    try {
        actions.add("jump");
    } catch (const std::runtime_error&) {
        duplicate = true;
    }
    require(duplicate, "a duplicate action is refused");

    // Keyboard: held, pressed once, released once.
    Controls keyboard(actions);
    keyboard.bindings.bind(left, Source::key(Key::A));
    keyboard.bindings.bind(left, Source::key(Key::Left));
    keyboard.bindings.bind(right, Source::key(Key::D));
    keyboard.bindings.bind(jump, Source::key(Key::Space));
    Devices devices;
    require(!keyboard.update(devices).held(jump), "nothing is held at rest");
    devices.setKey(Key::Space, true);
    require(keyboard.update(devices).pressed(jump) && keyboard.frame().held(jump), "a key press is an edge");
    require(!keyboard.update(devices).pressed(jump) && keyboard.frame().held(jump),
            "the edge is reported once");
    devices.setKey(Key::Space, false);
    require(keyboard.update(devices).released(jump) && !keyboard.frame().held(jump), "a release is an edge");
    require(!keyboard.update(devices).released(jump), "the release is reported once");

    // Two keys for one action: either holds it; opposite actions make an axis.
    devices.setKey(Key::Left, true);
    require(near(keyboard.update(devices).axis(left, right), -1), "the second key of an action works");
    devices.setKey(Key::D, true);
    require(near(keyboard.update(devices).axis(left, right), 0), "opposite actions cancel");
    devices.releaseAll();
    require(keyboard.update(devices).released(left) && near(keyboard.frame().axis(left, right), 0),
            "losing focus lets go of everything");

    // Gamepad: a stick half is analogue with a dead zone, and still presses the action.
    Controls pad(actions);
    pad.bindings.gamepad = 1;
    pad.bindings.bind(left, Source::axis(GamepadAxis::LeftX, -1));
    pad.bindings.bind(right, Source::axis(GamepadAxis::LeftX, +1));
    pad.bindings.bind(right, Source::button(GamepadButton::DpadRight));
    pad.bindings.bind(jump, Source::button(GamepadButton::South));
    Gamepad& second = devices.gamepads[1];
    second.axes[index(GamepadAxis::LeftX)] = 0.9;
    require(near(pad.update(devices).value(right), 0), "a pad that is not connected reads nothing");
    second.connected = true;
    require(near(pad.update(devices).value(right), (0.9 - 0.25) / 0.75) && pad.frame().held(right),
            "stick deflection is rescaled past the dead zone");
    second.axes[index(GamepadAxis::LeftX)] = 0.2;
    require(near(pad.update(devices).value(right), 0) && pad.frame().released(right),
            "the dead zone reads zero");
    second.axes[index(GamepadAxis::LeftX)] = -0.5;
    require(near(pad.update(devices).value(left), 1.0 / 3) && !pad.frame().held(left),
            "a light push has a value but is not a press");
    second.buttons.set(index(GamepadButton::DpadRight));
    require(near(pad.update(devices).value(right), 1), "the strongest source of an action wins");

    // Two players: the keyboard player does not hear the pad, the first pad is not the second.
    second.buttons.set(index(GamepadButton::South));
    require(pad.update(devices).pressed(jump) && !keyboard.update(devices).held(jump),
            "players are separate");
    pad.bindings.gamepad = 0;
    require(!pad.update(devices).held(jump), "a player reads only its own pad");
    pad.bindings.gamepad = -1;
    require(pad.update(devices).held(jump), "gamepad -1 reads any pad");

    // Text form: names, a round trip, unknown actions ignored, unknown sources refused.
    require(name(Source::key(Key::LeftShift)) == "Key:LeftShift" &&
                name(Source::axis(GamepadAxis::LeftY, -1)) == "Pad:LeftY-",
            "sources have names");
    require(sourceNamed("Pad:RightTrigger+") == Source::axis(GamepadAxis::RightTrigger, 1) &&
                sourceNamed("Key:7") == Source::key(Key::Digit7),
            "sources are found by name");
    for (int k = 1; k < static_cast<int>(Key::Count); ++k) {
        const Key key = static_cast<Key>(k);
        require(keyNamed(name(key)) == key, "key name round trip: " + std::string(name(key)));
    }
    pad.bindings.gamepad = 1;
    const std::string text = toJson(actions, pad.bindings);
    const Bindings loaded = bindingsFromJson(actions, text);
    require(loaded.gamepad == 1 && loaded.entries.size() == pad.bindings.entries.size() &&
                loaded.sources(right) == pad.bindings.sources(right) && near(loaded.deadZone, 0.25),
            "bindings round trip through JSON");
    const Bindings partial =
        bindingsFromJson(actions, R"({"actions": {"jump": ["Key:K"], "dance": ["Key:Q"]}})");
    require(partial.entries.size() == 1 && partial.sources(jump).front() == Source::key(Key::K) &&
                partial.gamepad == -1,
            "unknown actions are ignored, missing fields default");
    bool refused = false;
    try {
        bindingsFromJson(actions, R"({"actions": {"jump": ["Key:Hyper"]}})");
    } catch (const std::runtime_error&) {
        refused = true;
    }
    require(refused, "an unknown source is refused");

    // A script drives the same actions with no device.
    ActionScript script;
    script.hold(right, 0.0, 1.5).tap(jump, 0.6, 0.1);
    Controls ghost(actions);
    require(ghost.update(script.valuesAt(0.0)).pressed(right), "a script presses");
    require(!ghost.update(script.valuesAt(0.5)).pressed(right) && ghost.frame().held(right),
            "a script holds");
    require(ghost.update(script.valuesAt(0.65)).pressed(jump), "a script taps");
    require(ghost.update(script.valuesAt(0.75)).released(jump), "a tap ends");
    require(ghost.update(script.valuesAt(1.6)).released(right) && near(script.duration(), 1.5),
            "a script ends");
    ghost.reset();
    require(!ghost.update(script.valuesAt(2.0)).released(right), "reset forgets what was held");

    std::printf("engine.input.controls: passed\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "engine.input.controls FAILED: %s\n", error.what());
    return 1;
}
