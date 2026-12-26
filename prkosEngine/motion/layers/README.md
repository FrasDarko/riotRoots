# layers

One character's pose, put together from layers: the shape of the body, the turn over in the plane of play, the
turn about her own axis, the bat and the contacts each have a driver of their own and are combined for every
moment drawn. It reads the controller (`platformer`) and the generators (`animator`) and writes to neither, so
how she moves and strikes cannot depend on it.

| Header | Gives you |
| --- | --- |
| `prkos/motion/layers/neutralPose.hpp` | `NeutralPose`: a pose without place, facing and spin; `neutralOf` takes a solved pose apart, `placed` puts one where it belongs |
| `prkos/motion/layers/layerList.hpp` | `Layer`: the layers in their order; `LayerSettings`: mute, solo and weight of each |
| `prkos/motion/layers/animation.hpp` | `Animation`: all a designer sets, with its versioned file |
| `prkos/motion/layers/composer.hpp` | `Composer`: one character's layers, `compose(Input)` every drawn frame |

Depends on: `prkos::math`, `prkos::rig`, `prkos::biped`, `prkos::platformer`, `prkos::animator`.
Target: `prkos::layers`. Units: game units (4 cm), y down, in the world; centimetres, x forward, y up, z to her
right, in the neutral frame.

```cpp
layers::Animation animation;                          // borrowed: a tool edits it live
layers::Composer composer(body, animation);
const biped::Solved& her = composer.compose({.generated = frame.solved, .box = drawnPlace});
```

Whoever draws both ways (the game's `BatterTuning::layered`) keeps the generators running either way: they tell
the body about climbs, and the layers start from what they pose.

Tests: `engine.layers.*` (each part by itself) and `game.layered.*` (in play).
