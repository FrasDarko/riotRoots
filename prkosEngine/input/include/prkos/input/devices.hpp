/// @file
/// @brief The state of the input devices: which keys and buttons are down, where the sticks are.
/// @details This is the only place raw devices appear. The platform layer writes into a `Devices` as
/// events arrive (`prkos::platform::feedInput`); everything else reads actions through bindings and
/// never asks about a key. Keys are named by their position on the keyboard, not by the letter the
/// user's layout prints on them, so WASD is the same four keys on every layout.
///
/// @code
///   prkos::input::Devices devices;
///   devices.setKey(prkos::input::Key::A, true);                       // what the platform layer does
///   devices.gamepads[0].connected = true;
///   devices.gamepads[0].axes[index(prkos::input::GamepadAxis::LeftX)] = -0.8;
///   devices.releaseAll();                                             // the window lost focus
/// @endcode
#pragma once
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace prkos::input {

/// @brief A key by its position on a US keyboard.
enum class Key : std::uint8_t {
    Unknown,
    A,
    B,
    C,
    D,
    E,
    F,
    G,
    H,
    I,
    J,
    K,
    L,
    M,
    N,
    O,
    P,
    Q,
    R,
    S,
    T,
    U,
    V,
    W,
    X,
    Y,
    Z,
    Digit0,
    Digit1,
    Digit2,
    Digit3,
    Digit4,
    Digit5,
    Digit6,
    Digit7,
    Digit8,
    Digit9,
    Left,
    Right,
    Up,
    Down,
    Space,
    Enter,
    Escape,
    Tab,
    Backspace,
    Delete,
    Insert,
    Home,
    End,
    PageUp,
    PageDown,
    LeftShift,
    RightShift,
    LeftCtrl,
    RightCtrl,
    LeftAlt,
    RightAlt,
    Minus,
    Equals,
    LeftBracket,
    RightBracket,
    Backslash,
    Semicolon,
    Quote,
    Grave,
    Comma,
    Period,
    Slash,
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
    Keypad0,
    Keypad1,
    Keypad2,
    Keypad3,
    Keypad4,
    Keypad5,
    Keypad6,
    Keypad7,
    Keypad8,
    Keypad9,
    KeypadEnter,
    Count
};

/// @brief A gamepad button, named by position (South is A on an Xbox pad, Cross on a PlayStation pad).
enum class GamepadButton : std::uint8_t {
    South,
    East,
    West,
    North,
    Back,
    Guide,
    Start,
    LeftStick,
    RightStick,
    LeftShoulder,
    RightShoulder,
    DpadUp,
    DpadDown,
    DpadLeft,
    DpadRight,
    Count
};

/// @brief A gamepad axis. Sticks run -1..1 (x right, y down); triggers 0..1.
enum class GamepadAxis : std::uint8_t { LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger, Count };

constexpr std::size_t index(Key k) {
    return static_cast<std::size_t>(k);
}
constexpr std::size_t index(GamepadButton b) {
    return static_cast<std::size_t>(b);
}
constexpr std::size_t index(GamepadAxis a) {
    return static_cast<std::size_t>(a);
}

/// @brief The name used in binding files and shown to the user: "A", "Left", "Space", "LeftShift".
std::string_view name(Key key);
std::string_view name(GamepadButton button);
std::string_view name(GamepadAxis axis);
std::optional<Key> keyNamed(std::string_view name);
std::optional<GamepadButton> gamepadButtonNamed(std::string_view name);
std::optional<GamepadAxis> gamepadAxisNamed(std::string_view name);

/// @brief How many gamepads are tracked at once.
inline constexpr int maxGamepads = 4;

/// @brief One gamepad slot.
struct Gamepad {
    bool connected = false;
    std::bitset<static_cast<std::size_t>(GamepadButton::Count)> buttons;
    std::array<double, static_cast<std::size_t>(GamepadAxis::Count)> axes{};
};

/// @brief Every device's state at one moment.
struct Devices {
    std::bitset<static_cast<std::size_t>(Key::Count)> keys;
    std::array<Gamepad, maxGamepads> gamepads{};

    void setKey(Key key, bool down) {
        keys.set(index(key), down);
    }
    bool key(Key k) const {
        return keys.test(index(k));
    }
    /// @brief Let go of everything: call when the window loses focus, so no key stays stuck down.
    void releaseAll();
};

} // namespace prkos::input
