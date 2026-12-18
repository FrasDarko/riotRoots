/// @file
/// @brief Keeps a `prkos::input::Devices` up to date from SDL events: keyboard and gamepads.
/// @details This is the one place where SDL's key and gamepad codes are translated into the engine's.
/// Hand it every event of the frame loop; it opens gamepads as they are plugged in, gives each a slot
/// (the first free of `prkos::input::maxGamepads`), and lets go of everything when the window loses
/// focus so no key stays stuck.
///
/// @code
///   prkos::platform::VideoSession video;
///   prkos::platform::InputDevices input;                      // gamepad subsystem on; off at scope exit
///   prkos::input::Controls player(actions);
///   for (SDL_Event event; SDL_PollEvent(&event);) {
///       input.handle(event);
///   }
///   const prkos::input::ActionFrame& frame = player.update(input.state());
/// @endcode
#pragma once
#include "prkos/input/devices.hpp"
#include "prkos/platform/sdl.hpp"

#include <array>

namespace prkos::platform {

/// @brief The engine key for an SDL scancode, `Key::Unknown` for one the engine does not name.
input::Key keyOf(SDL_Scancode scancode);

/// @brief Owns the open gamepads and the device state.
class InputDevices {
public:
    /// @pre A VideoSession is alive. A missing gamepad subsystem is not an error: the keyboard works.
    InputDevices();
    ~InputDevices();
    InputDevices(const InputDevices&) = delete;
    InputDevices& operator=(const InputDevices&) = delete;

    /// @brief Apply one event. @return Whether it was a keyboard, gamepad or focus event.
    bool handle(const SDL_Event& event);
    const input::Devices& state() const {
        return devices;
    }

private:
    int slotOf(SDL_JoystickID id) const;

    input::Devices devices;
    std::array<SDL_Gamepad*, input::maxGamepads> pads{};
    std::array<SDL_JoystickID, input::maxGamepads> ids{};
    bool gamepadsStarted = false;
};

} // namespace prkos::platform
