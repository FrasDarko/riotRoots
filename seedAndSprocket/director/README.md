# director

Everything about where the game looks. Headless: it knows no window, no renderer, no level and no rules of
play. The game says each frame whom play is about (`Subject`: where, how fast, where they will land) and draws
the view it is given.

| Header | Gives you |
| --- | --- |
| `director/director.hpp` | `Director`: decides what leads the camera, and is all the game talks to |
| `director/activeGameplay.hpp` | `ActiveGameplay`: the camera of play, made of layers |
| `director/layers.hpp` | the layers: `SpeedWidth`, `Ground`, `LookAhead`, `Raise`, `KeepInView` |
| `director/shot.hpp` | `Shot`: anything that says step by step what is shown |
| `director/route.hpp` | `Route`: measured trips through a level (`--route`), a shot |
| `director/rig.hpp` | `CameraRig`: the mechanics - easing, exact following, travelling in one movement (`prkos::sokrat::ViewPath`) |
| `director/tuningFile.hpp` | the numbers of the camera of play from `assets/director/active-gameplay.json` |
| `director/framing.hpp` | `Framing`, `Subject`, `Moment`: the values these exchange |

Depends on: `prkos::geometry`, `prkos::math`, `prkos::sokrat`. Target: `seedAndSprocket::director`.

## From whom to a view

```
game: Subject ──▶ Director ──▶ Shot (ActiveGameplay, Route, ...) ──▶ Framing ──▶ CameraRig ──▶ prkos::Camera
```

The rig shows a shot's framing exactly; a shot is as smooth as it makes itself.

## Example

```cpp
#include "director/director.hpp"

using namespace seedAndSprocket::director;
Director director;
director.begin(her, 25);                        // a cut to play, 25 m across
director.follow(her, owed);                     // each frame; `owed`: simulated seconds not stepped yet
director.step(1.0 / 120, {});                   // each simulation step
const prkos::Camera view = director.view(alpha);
```

## Tuning

`assets/director/active-gameplay.json` is read again whenever it is saved, while the game runs. Lengths are
shares of the picture, so they suit every zoom.

| Number | Meaning |
| --- | --- |
| `raise.feet` | how far from the lower edge the ground she stands on is |
| `lookAhead.share`, `.seconds`, `.turnSeconds` | how far ahead at full speed, how fast, and how fast to the other side |
| `ground.hold` | how high she jumps before the view goes up with her |
| `ground.fallSeconds`, `.fallReach` | how long before a landing the view goes there, and how far below her at most |
| `speedWidth.more`, `.runFrom`, `.runFull`, `.fallFrom`, `.fallFull` | how much wider, and between which speeds |
| `keepInView.*` | the least left at the edges |

## Adding to it

- **A layer**: a class with `Tuning` and `apply` in `layers.hpp`, a member and a line in `ActiveGameplay`, its
  numbers in `tuningFile.cpp`, a rule in `tests/directorTests.cpp`.
- **A directed scene**: a class derived from `Shot`, given to `Director::stage`; `stage(nullptr)` gives the camera
  back to play, which travels there.

## Rules

- **It moves in simulated steps**, the same at every frame rate; `view()` blends the last two.
- **It never leaps in play.** Only `begin()`, `place()` and the first step of a staged shot cut.
- **What it shows never depends on what is ready to be drawn**, so when a character takes commands does not
  either.
