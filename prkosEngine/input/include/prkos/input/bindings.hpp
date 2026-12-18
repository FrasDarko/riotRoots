/// @file
/// @brief Bindings: which keys, buttons and stick directions drive which action, for one player.
/// @details A `Bindings` is data the user can change and a game can save. Several sources may drive
/// one action (A and the left arrow and the stick's left half); the strongest wins. A stick direction
/// is a source like any other, so a digital action works from a stick and an analogue one from keys.
///
/// The text form is JSON, one list of source names per action:
/// `{"gamepad": 0, "actions": {"left": ["Key:A", "Key:Left", "Pad:DpadLeft", "Pad:LeftX-"], "jump":
/// ["Key:Space", "Pad:South"]}}`
///
/// @code
///   using namespace prkos::input;
///   Bindings keys;
///   keys.bind(left, Source::key(Key::A));
///   keys.bind(left, Source::axis(GamepadAxis::LeftX, -1));     // the stick's left half
///   keys.bind(jump, Source::button(GamepadButton::South));
///   keys.gamepad = 0;                                          // this player's pad; -1 = any pad
///   std::string saved = toJson(actions, keys);
///   Bindings loaded = bindingsFromJson(actions, saved);
/// @endcode
#pragma once
#include "prkos/input/actions.hpp"
#include "prkos/input/devices.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace prkos::input {

/// @brief One thing on a device that can drive an action.
struct Source {
    enum class Kind { Key, GamepadButton, GamepadAxis };
    Kind kind = Kind::Key;
    Key keyCode = Key::Unknown;
    GamepadButton buttonCode = GamepadButton::South;
    GamepadAxis axisCode = GamepadAxis::LeftX;
    double direction = 1; ///< For an axis: +1 its positive half, -1 its negative half.

    static Source key(Key k) {
        return {Kind::Key, k, GamepadButton::South, GamepadAxis::LeftX, 1};
    }
    static Source button(GamepadButton b) {
        return {Kind::GamepadButton, Key::Unknown, b, GamepadAxis::LeftX, 1};
    }
    static Source axis(GamepadAxis a, double direction) {
        return {Kind::GamepadAxis, Key::Unknown, GamepadButton::South, a, direction < 0 ? -1.0 : 1.0};
    }
    bool operator==(const Source&) const = default;
};

/// @brief The source's name in binding files: "Key:A", "Pad:South", "Pad:LeftX-", "Pad:RightTrigger+".
std::string name(const Source& source);
/// @brief The source with this name. @throws std::runtime_error when the name means nothing.
Source sourceNamed(std::string_view name);

/// @brief One player's bindings.
struct Bindings {
    struct Entry {
        ActionId action;
        Source source;
    };
    std::vector<Entry> entries;
    int gamepad = -1;            ///< The gamepad slot these bindings read; -1 reads every connected pad.
    double deadZone = 0.25;      ///< Stick deflection below this is nothing; above it is rescaled to 0..1.
    double pressThreshold = 0.5; ///< An action is held when its value reaches this.

    /// @brief Add a source to an action. (Out of line: inlined into a run of calls, MinGW GCC 13 reports a
    /// false -Wstringop-overflow.)
    void bind(ActionId action, Source source);
    /// @brief Remove every source of an action.
    void clear(ActionId action);
    /// @brief The sources of an action, in the order they were bound.
    std::vector<Source> sources(ActionId action) const;
    /// @brief The value of each action for a device state (0..1, the strongest of its sources).
    std::array<double, maxActions> values(const Devices& devices) const;
};

/// @brief Bindings as JSON text. Actions without a source are written as empty lists.
std::string toJson(const ActionSet& actions, const Bindings& bindings);
/// @brief Bindings from JSON text. Unknown action names are ignored, so an old file loads in a newer
/// game. @throws std::runtime_error for text that is not valid or names an unknown source.
Bindings bindingsFromJson(const ActionSet& actions, std::string_view json);

} // namespace prkos::input
