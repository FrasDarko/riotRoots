/// @file
/// @brief Controls: one player's actions frame by frame, from devices or from anything else.
/// @details A `Controls` turns action values into `ActionFrame`s with their pressed and released
/// edges. Where the values come from is the caller's choice per frame: devices through bindings, a
/// recording being played back, a script of timed presses, a program that plays. That is the whole of
/// "who controls this character": swap the source and nothing else changes.
///
/// `ActionScript` is the simplest non-device source: timed presses and releases. Tests and tools use
/// it to drive a character through an exact sequence.
///
/// @code
///   using namespace prkos::input;
///   Controls playerOne(actions), playerTwo(actions);
///   playerOne.bindings = keyboardBindings;
///   playerTwo.bindings = gamepadBindings;                       // .gamepad = 0
///   // each frame:
///   const ActionFrame& one = playerOne.update(devices);
///   const ActionFrame& two = playerTwo.update(devices);
///
///   ActionScript script;                                        // or: a scripted player
///   script.hold(right, 0.0, 1.5).tap(jump, 0.6);
///   const ActionFrame& ghost = ghostControls.update(script.valuesAt(time));
/// @endcode
#pragma once
#include "prkos/input/actions.hpp"
#include "prkos/input/bindings.hpp"
#include "prkos/input/devices.hpp"

#include <array>
#include <vector>

namespace prkos::input {

/// @brief One player's controls.
class Controls {
public:
    Controls() = default;
    explicit Controls(const ActionSet& actions) : count_(actions.count()) {}

    Bindings bindings;

    /// @brief Next frame from the devices, through `bindings`.
    const ActionFrame& update(const Devices& devices);
    /// @brief Next frame from given action values (0..1 by action index).
    const ActionFrame& update(const std::array<double, maxActions>& values);
    /// @brief The frame last produced.
    const ActionFrame& frame() const {
        return frame_;
    }
    /// @brief Forget what is held, so nothing counts as released or still down after a pause.
    void reset() {
        frame_ = {};
    }

private:
    ActionFrame frame_;
    int count_ = maxActions;
};

/// @brief Timed presses and releases of actions.
class ActionScript {
public:
    /// @brief Hold an action from `fromSeconds` for `seconds`, at `value`.
    ActionScript& hold(ActionId action, double fromSeconds, double seconds, double value = 1);
    /// @brief A short press at `atSeconds`.
    ActionScript& tap(ActionId action, double atSeconds, double seconds = 0.05) {
        return hold(action, atSeconds, seconds);
    }
    /// @brief The value of every action at a time.
    std::array<double, maxActions> valuesAt(double seconds) const;
    /// @brief When the last hold ends.
    double duration() const;

private:
    struct Span {
        ActionId action;
        double from = 0;
        double to = 0;
        double value = 1;
    };
    std::vector<Span> spans_;
};

} // namespace prkos::input
