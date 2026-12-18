#include "prkos/platform/inputDevices.hpp"

#include <algorithm>

namespace prkos::platform {
namespace {
using input::GamepadAxis;
using input::GamepadButton;
using input::Key;

struct ScancodeKey {
    SDL_Scancode scancode;
    Key key;
};
constexpr ScancodeKey namedKeys[] = {
    {SDL_SCANCODE_LEFT, Key::Left},
    {SDL_SCANCODE_RIGHT, Key::Right},
    {SDL_SCANCODE_UP, Key::Up},
    {SDL_SCANCODE_DOWN, Key::Down},
    {SDL_SCANCODE_SPACE, Key::Space},
    {SDL_SCANCODE_RETURN, Key::Enter},
    {SDL_SCANCODE_ESCAPE, Key::Escape},
    {SDL_SCANCODE_TAB, Key::Tab},
    {SDL_SCANCODE_BACKSPACE, Key::Backspace},
    {SDL_SCANCODE_DELETE, Key::Delete},
    {SDL_SCANCODE_INSERT, Key::Insert},
    {SDL_SCANCODE_HOME, Key::Home},
    {SDL_SCANCODE_END, Key::End},
    {SDL_SCANCODE_PAGEUP, Key::PageUp},
    {SDL_SCANCODE_PAGEDOWN, Key::PageDown},
    {SDL_SCANCODE_LSHIFT, Key::LeftShift},
    {SDL_SCANCODE_RSHIFT, Key::RightShift},
    {SDL_SCANCODE_LCTRL, Key::LeftCtrl},
    {SDL_SCANCODE_RCTRL, Key::RightCtrl},
    {SDL_SCANCODE_LALT, Key::LeftAlt},
    {SDL_SCANCODE_RALT, Key::RightAlt},
    {SDL_SCANCODE_MINUS, Key::Minus},
    {SDL_SCANCODE_EQUALS, Key::Equals},
    {SDL_SCANCODE_LEFTBRACKET, Key::LeftBracket},
    {SDL_SCANCODE_RIGHTBRACKET, Key::RightBracket},
    {SDL_SCANCODE_BACKSLASH, Key::Backslash},
    {SDL_SCANCODE_SEMICOLON, Key::Semicolon},
    {SDL_SCANCODE_APOSTROPHE, Key::Quote},
    {SDL_SCANCODE_GRAVE, Key::Grave},
    {SDL_SCANCODE_COMMA, Key::Comma},
    {SDL_SCANCODE_PERIOD, Key::Period},
    {SDL_SCANCODE_SLASH, Key::Slash},
    {SDL_SCANCODE_KP_ENTER, Key::KeypadEnter},
    {SDL_SCANCODE_KP_0, Key::Keypad0},
    {SDL_SCANCODE_0, Key::Digit0},
};

template <typename Enum> Enum offset(Enum first, int by) {
    return static_cast<Enum>(static_cast<int>(first) + by);
}

int buttonOf(Uint8 button) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return static_cast<int>(GamepadButton::South);
    case SDL_GAMEPAD_BUTTON_EAST:
        return static_cast<int>(GamepadButton::East);
    case SDL_GAMEPAD_BUTTON_WEST:
        return static_cast<int>(GamepadButton::West);
    case SDL_GAMEPAD_BUTTON_NORTH:
        return static_cast<int>(GamepadButton::North);
    case SDL_GAMEPAD_BUTTON_BACK:
        return static_cast<int>(GamepadButton::Back);
    case SDL_GAMEPAD_BUTTON_GUIDE:
        return static_cast<int>(GamepadButton::Guide);
    case SDL_GAMEPAD_BUTTON_START:
        return static_cast<int>(GamepadButton::Start);
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:
        return static_cast<int>(GamepadButton::LeftStick);
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
        return static_cast<int>(GamepadButton::RightStick);
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return static_cast<int>(GamepadButton::LeftShoulder);
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return static_cast<int>(GamepadButton::RightShoulder);
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        return static_cast<int>(GamepadButton::DpadUp);
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        return static_cast<int>(GamepadButton::DpadDown);
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        return static_cast<int>(GamepadButton::DpadLeft);
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return static_cast<int>(GamepadButton::DpadRight);
    default:
        return -1;
    }
}

int axisOf(Uint8 axis) {
    switch (axis) {
    case SDL_GAMEPAD_AXIS_LEFTX:
        return static_cast<int>(GamepadAxis::LeftX);
    case SDL_GAMEPAD_AXIS_LEFTY:
        return static_cast<int>(GamepadAxis::LeftY);
    case SDL_GAMEPAD_AXIS_RIGHTX:
        return static_cast<int>(GamepadAxis::RightX);
    case SDL_GAMEPAD_AXIS_RIGHTY:
        return static_cast<int>(GamepadAxis::RightY);
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
        return static_cast<int>(GamepadAxis::LeftTrigger);
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
        return static_cast<int>(GamepadAxis::RightTrigger);
    default:
        return -1;
    }
}
} // namespace

input::Key keyOf(SDL_Scancode scancode) {
    if (scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_Z) {
        return offset(Key::A, scancode - SDL_SCANCODE_A);
    }
    if (scancode >= SDL_SCANCODE_1 && scancode <= SDL_SCANCODE_9) {
        return offset(Key::Digit1, scancode - SDL_SCANCODE_1);
    }
    if (scancode >= SDL_SCANCODE_F1 && scancode <= SDL_SCANCODE_F12) {
        return offset(Key::F1, scancode - SDL_SCANCODE_F1);
    }
    if (scancode >= SDL_SCANCODE_KP_1 && scancode <= SDL_SCANCODE_KP_9) {
        return offset(Key::Keypad1, scancode - SDL_SCANCODE_KP_1);
    }
    for (const ScancodeKey& entry : namedKeys) {
        if (entry.scancode == scancode) {
            return entry.key;
        }
    }
    return Key::Unknown;
}

InputDevices::InputDevices() {
    gamepadsStarted = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
}

InputDevices::~InputDevices() {
    for (SDL_Gamepad* pad : pads) {
        if (pad != nullptr) {
            SDL_CloseGamepad(pad);
        }
    }
    if (gamepadsStarted) {
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    }
}

int InputDevices::slotOf(SDL_JoystickID id) const {
    for (int i = 0; i < input::maxGamepads; ++i) {
        if (pads[static_cast<std::size_t>(i)] != nullptr && ids[static_cast<std::size_t>(i)] == id) {
            return i;
        }
    }
    return -1;
}

bool InputDevices::handle(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        const Key key = keyOf(event.key.scancode);
        if (key != Key::Unknown) {
            devices.setKey(key, event.type == SDL_EVENT_KEY_DOWN);
        }
        return true;
    }
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        devices.releaseAll();
        return true;
    case SDL_EVENT_GAMEPAD_ADDED: {
        if (slotOf(event.gdevice.which) >= 0) {
            return true;
        }
        const auto free = std::find(pads.begin(), pads.end(), nullptr);
        if (free == pads.end()) {
            return true; // every slot is taken: the extra pad is ignored
        }
        if (SDL_Gamepad* pad = SDL_OpenGamepad(event.gdevice.which)) {
            const auto slot = static_cast<std::size_t>(free - pads.begin());
            pads[slot] = pad;
            ids[slot] = event.gdevice.which;
            devices.gamepads[slot] = {};
            devices.gamepads[slot].connected = true;
        }
        return true;
    }
    case SDL_EVENT_GAMEPAD_REMOVED: {
        const int slot = slotOf(event.gdevice.which);
        if (slot >= 0) {
            SDL_CloseGamepad(pads[static_cast<std::size_t>(slot)]);
            pads[static_cast<std::size_t>(slot)] = nullptr;
            devices.gamepads[static_cast<std::size_t>(slot)] = {};
        }
        return true;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        const int slot = slotOf(event.gbutton.which);
        const int button = buttonOf(event.gbutton.button);
        if (slot >= 0 && button >= 0) {
            devices.gamepads[static_cast<std::size_t>(slot)].buttons.set(
                static_cast<std::size_t>(button), event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
        }
        return true;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const int slot = slotOf(event.gaxis.which);
        const int axis = axisOf(event.gaxis.axis);
        if (slot >= 0 && axis >= 0) {
            // SDL reports -32768..32767; the negative end is one step longer.
            devices.gamepads[static_cast<std::size_t>(slot)].axes[static_cast<std::size_t>(axis)] =
                std::max(-1.0, event.gaxis.value / 32767.0);
        }
        return true;
    }
    default:
        return false;
    }
}

} // namespace prkos::platform
