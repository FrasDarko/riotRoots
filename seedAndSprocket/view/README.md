# view

Where the game looks, how far loading is, and where a strike would send an enemy. Headless:
the camera knows no window, no renderer and no
character; the game tells it where to look and draws what it shows.

| Header | Gives you |
| --- | --- |
| `view/loadProgress.hpp` | `LoadProgress`: the stage, the share done and the seconds left while a level loads; `game/loadingScreen` draws it |
| `view/launchSketch.hpp` | `LaunchSketch`: the ring about an enemy in reach, the way to the one it would run into and the ring about that one, as sprites made of the explosion's own shards (`pollen-burst.json`); the game gives them to the renderer |
| `view/cornerPanel.hpp` | `CornerPanel`: rows of text and buttons in the corner, where each lies and what a click does; `game/cornerDrawing` draws it |
| `view/sliderPanel.hpp` | `SliderPanel`: sliders in columns along the bottom of the picture, where each lies and what a press and a drag set; `game/sliderDrawing` draws it |
| `view/followingEffects.hpp` | `FollowingEffects`: one playing effect for each thing near the view, such as the enemies, and none for what is gone |
| `view/freeCamera.hpp` | `FreeCamera`: flown with the keyboard, following a place with the same smoothing, or on its way to another one in a single movement (`prkos::sokrat::ViewPath`) |

Depends on: `prkos::geometry`, `prkos::sokrat`, `prkos::aether`. Target: `seedAndSprocket::view`.

## Example

```cpp
#include "view/freeCamera.hpp"

seedAndSprocket::FreeCamera camera;
camera.focus({112, 20}, 8);                     // 8 m across around the batter
camera.travelTo({290, 20}, 8);                  // to the Crawler: out, across and in again
while (camera.travelling()) {
    camera.lookAt({290, 20});                   // which may walk on meanwhile
    camera.step(1.0 / 120, {});
    bool takesCommands = camera.shows({290, 20}, 2.5);
}
```

## Rules

- **It moves in simulated steps**, the same at every frame rate; `interpolated()` blends the last two.
- **It never leaps in play.** `focus()` and `frame()` are for the start; everything else eases or travels, and a
  change of mind on the way keeps the speed it has.
- **What it shows never depends on what is ready to be drawn**, so when a character takes commands does not
  either.
