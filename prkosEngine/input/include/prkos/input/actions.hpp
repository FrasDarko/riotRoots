/// @file
/// @brief Actions: what a game can be told to do, and their state in one frame.
/// @details A game names its actions once ("left", "jump", "swing") in an `ActionSet`; the engine does
/// not know what they mean. Each frame every action has a value in 0..1 — 1 for a held key, the
/// deflection for a stick or a trigger — and three flags: held, pressed this frame, released this
/// frame. Gameplay code reads only these, so it does not care whether a keyboard, a gamepad, a
/// recording or a program is in control.
///
/// @code
///   using namespace prkos::input;
///   ActionSet actions;
///   const ActionId left = actions.add("left"), right = actions.add("right"), jump = actions.add("jump");
///   ...
///   const ActionFrame& frame = controls.update(devices);        // see controls.hpp
///   double run = frame.axis(left, right);                       // -1..1
///   if (frame.pressed(jump)) { /* start a jump */ }
/// @endcode
#pragma once
#include <array>
#include <bitset>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::input {

/// @brief The most actions a set may hold: frames are fixed-size values.
inline constexpr int maxActions = 48;

/// @brief An action of an `ActionSet`.
struct ActionId {
    int index = -1;
    constexpr bool valid() const {
        return index >= 0;
    }
    constexpr bool operator==(const ActionId&) const = default;
};

/// @brief The named actions of a game.
class ActionSet {
public:
    /// @brief Add an action. @throws std::runtime_error for a duplicate name or more than `maxActions`.
    ActionId add(std::string name);
    int count() const {
        return static_cast<int>(names_.size());
    }
    const std::string& name(ActionId id) const {
        return names_[static_cast<std::size_t>(id.index)];
    }
    std::optional<ActionId> find(std::string_view name) const;

private:
    std::vector<std::string> names_;
};

/// @brief The state of every action in one frame.
struct ActionFrame {
    std::array<double, maxActions> values{}; ///< 0..1 per action.
    std::bitset<maxActions> heldBits;
    std::bitset<maxActions> pressedBits;
    std::bitset<maxActions> releasedBits;

    double value(ActionId a) const {
        return values[static_cast<std::size_t>(a.index)];
    }
    bool held(ActionId a) const {
        return heldBits.test(static_cast<std::size_t>(a.index));
    }
    /// @brief Went down this frame.
    bool pressed(ActionId a) const {
        return pressedBits.test(static_cast<std::size_t>(a.index));
    }
    /// @brief Went up this frame.
    bool released(ActionId a) const {
        return releasedBits.test(static_cast<std::size_t>(a.index));
    }
    /// @brief Two opposite actions as one axis: `value(positive) - value(negative)`, -1..1.
    double axis(ActionId negative, ActionId positive) const {
        return value(positive) - value(negative);
    }
};

} // namespace prkos::input
