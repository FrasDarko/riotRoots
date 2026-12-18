# input

Device-independent controls. A game names its **actions**; **bindings** say which keys, buttons and
stick directions drive them for one player; **controls** turn that into a frame of action states with
pressed and released edges. Gameplay reads actions only, so a keyboard, a gamepad, a recording, a
script or a program can be in control without the gameplay knowing.

| Header | Gives you |
| --- | --- |
| `prkos/input/devices.hpp` | `Key`, `GamepadButton`, `GamepadAxis`, `Devices` (the raw state the platform layer fills in) |
| `prkos/input/actions.hpp` | `ActionSet` (a game's named actions), `ActionId`, `ActionFrame` (value, held, pressed, released) |
| `prkos/input/bindings.hpp` | `Source`, `Bindings` (per player; several sources per action), JSON text form |
| `prkos/input/controls.hpp` | `Controls` (one player's frames, from devices or from given values), `ActionScript` (timed presses) |

Depends on: nothing (JSON privately). No SDL: `prkos::platform::feedInput` translates SDL events into a
`Devices`. Target: `prkos::input`.

## Example

```cpp
#include "prkos/input/controls.hpp"

using namespace prkos::input;

ActionSet actions;
const ActionId left = actions.add("left"), right = actions.add("right"), jump = actions.add("jump");

Controls player(actions);
player.bindings.bind(left, Source::key(Key::A));
player.bindings.bind(right, Source::key(Key::D));
player.bindings.bind(left, Source::axis(GamepadAxis::LeftX, -1));
player.bindings.bind(right, Source::axis(GamepadAxis::LeftX, +1));
player.bindings.bind(jump, Source::key(Key::Space));
player.bindings.bind(jump, Source::button(GamepadButton::South));

Devices devices;                                   // filled by the platform layer from events
// every frame:
const ActionFrame& frame = player.update(devices);
double run = frame.axis(left, right);              // -1..1, analogue from a stick
if (frame.pressed(jump)) { /* ... */ }
```

## How it is meant to be used

- **More players:** one `Controls` per player, each with its own `Bindings`. Two players on one
  keyboard bind different keys; a player on a pad sets `bindings.gamepad` to its slot.
- **More devices:** a new kind of device adds a `Source::Kind` and a few lines in `Bindings::values`
  and in the platform layer's translation. Gameplay code does not change.
- **No device at all:** `Controls::update(values)` takes action values from anywhere. `ActionScript`
  produces them from timed presses, for tests and for tools that replay an exact sequence.
- **Keys are positions**, not letters: `Key::A` is the key left of S on every layout, which is what
  movement keys want. Text input is a different matter and does not go through actions.
- **Saving:** `toJson` / `bindingsFromJson`. Unknown action names in a file are ignored, so a saved
  file survives the game's actions changing.
