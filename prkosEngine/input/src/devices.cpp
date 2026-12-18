#include "prkos/input/devices.hpp"

namespace prkos::input {
namespace {
constexpr std::array<std::string_view, static_cast<std::size_t>(Key::Count)> keyNames{
    "Unknown",     "A",
    "B",           "C",
    "D",           "E",
    "F",           "G",
    "H",           "I",
    "J",           "K",
    "L",           "M",
    "N",           "O",
    "P",           "Q",
    "R",           "S",
    "T",           "U",
    "V",           "W",
    "X",           "Y",
    "Z",           "0",
    "1",           "2",
    "3",           "4",
    "5",           "6",
    "7",           "8",
    "9",           "Left",
    "Right",       "Up",
    "Down",        "Space",
    "Enter",       "Escape",
    "Tab",         "Backspace",
    "Delete",      "Insert",
    "Home",        "End",
    "PageUp",      "PageDown",
    "LeftShift",   "RightShift",
    "LeftCtrl",    "RightCtrl",
    "LeftAlt",     "RightAlt",
    "Minus",       "Equals",
    "LeftBracket", "RightBracket",
    "Backslash",   "Semicolon",
    "Quote",       "Grave",
    "Comma",       "Period",
    "Slash",       "F1",
    "F2",          "F3",
    "F4",          "F5",
    "F6",          "F7",
    "F8",          "F9",
    "F10",         "F11",
    "F12",         "Keypad0",
    "Keypad1",     "Keypad2",
    "Keypad3",     "Keypad4",
    "Keypad5",     "Keypad6",
    "Keypad7",     "Keypad8",
    "Keypad9",     "KeypadEnter"};
constexpr std::array<std::string_view, static_cast<std::size_t>(GamepadButton::Count)> buttonNames{
    "South",      "East",         "West",          "North",  "Back",     "Guide",    "Start",    "LeftStick",
    "RightStick", "LeftShoulder", "RightShoulder", "DpadUp", "DpadDown", "DpadLeft", "DpadRight"};
constexpr std::array<std::string_view, static_cast<std::size_t>(GamepadAxis::Count)> axisNames{
    "LeftX", "LeftY", "RightX", "RightY", "LeftTrigger", "RightTrigger"};

template <typename Enum, std::size_t N>
std::optional<Enum> find(const std::array<std::string_view, N>& names, std::string_view wanted) {
    for (std::size_t i = 0; i < N; ++i) {
        if (names[i] == wanted) {
            return static_cast<Enum>(i);
        }
    }
    return std::nullopt;
}
} // namespace

std::string_view name(Key key) {
    return keyNames[index(key)];
}
std::string_view name(GamepadButton button) {
    return buttonNames[index(button)];
}
std::string_view name(GamepadAxis axis) {
    return axisNames[index(axis)];
}
std::optional<Key> keyNamed(std::string_view wanted) {
    return find<Key>(keyNames, wanted);
}
std::optional<GamepadButton> gamepadButtonNamed(std::string_view wanted) {
    return find<GamepadButton>(buttonNames, wanted);
}
std::optional<GamepadAxis> gamepadAxisNamed(std::string_view wanted) {
    return find<GamepadAxis>(axisNames, wanted);
}

void Devices::releaseAll() {
    keys.reset();
    for (Gamepad& pad : gamepads) {
        pad.buttons.reset();
        pad.axes = {};
    }
}

} // namespace prkos::input
