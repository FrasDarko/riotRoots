# view

How far loading is, where a strike would send an enemy, and the panels over the picture. Headless: it is
worked out here and drawn by the game. Where the game looks is the director's (`director/`).

| Header | Gives you |
| --- | --- |
| `view/loadProgress.hpp` | `LoadProgress`: the stage, the share done and the seconds left while a level loads; `game/loadingScreen` draws it |
| `view/launchSketch.hpp` | `LaunchSketch`: the ring about an enemy in reach, the way to the one it would run into and the ring about that one, as sprites made of the explosion's own shards (`pollen-burst.json`); the game gives them to the renderer |
| `view/cornerPanel.hpp` | `CornerPanel`: rows of text and buttons in the corner, where each lies and what a click does; `game/cornerDrawing` draws it |
| `view/sliderPanel.hpp` | `SliderPanel`: sliders in columns along the bottom of the picture, where each lies and what a press and a drag set; `game/sliderDrawing` draws it |
| `view/followingEffects.hpp` | `FollowingEffects`: one playing effect for each thing near the view, such as the enemies, and none for what is gone |

Depends on: `prkos::geometry`, `prkos::sokrat`, `prkos::aether`. Target: `seedAndSprocket::view`.
