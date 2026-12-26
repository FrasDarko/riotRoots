# layers

One character's pose, put together from layers: the shape of the body, the turn over in the plane of play, the
turn about her own axis, the bat and the contacts each have a driver of their own and are combined for every
moment drawn. It reads the controller (`platformer`) and the generators (`animator`) and writes to neither, so
how she moves and strikes cannot depend on it.

| Header | Gives you |
| --- | --- |
| `prkos/motion/layers/neutralPose.hpp` | `NeutralPose`: a pose without place, facing and spin; `neutralOf` takes a solved pose apart, `placed` puts one where it belongs |
| `prkos/motion/layers/state.hpp` | `State`: what she is doing, as the layers tell it apart; in the air by the vertical speed as a share of the jump's |
| `prkos/motion/layers/shape.hpp` | `Shape`: a pose in the air as directions of the parts in the plane of play; `Shapes`: the built-in ones; `posed` lays the bones along one |
| `prkos/motion/layers/transition.hpp` | `Transition`: what a new pose differs from the last picture by, faded away; one mechanism for every change |
| `prkos/motion/layers/layerList.hpp` | `Layer`: the layers in their order; `LayerSettings`: mute, solo and weight of each |
| `prkos/motion/layers/animation.hpp` | `Animation`: all a designer sets, with its versioned file; `numbersOf` lists every number once for files and sliders |
| `prkos/motion/layers/composer.hpp` | `Composer`: one character's layers, `compose(Moment)` every drawn frame |

Depends on: `prkos::math`, `prkos::rig`, `prkos::biped`, `prkos::platformer`, `prkos::animator`.
Target: `prkos::layers`. Units: game units (4 cm), y down, in the world; centimetres, x forward, y up, z to her
right, in the neutral frame.

```cpp
layers::Animation animation;                          // borrowed: a tool edits it live
layers::Composer composer(body, animation);
const layers::State state = layers::stateOf(animation.air, {.move = frame.move, .risePerJump = up / jumpSpeed});
const biped::Solved& her = composer.compose({.generated = frame.unswungSolved, .state = state, .box = drawnPlace,
                                             .yawDeg = frame.yawDeg, .seconds = dt});
```

## How a pose comes about

1. **Base.** On the ground, on a slope and on a wall the generators' pose without the swing
   (`animator::Overlay::unswungWanted`), taken apart into the neutral frame. In the air one of the shapes, going a
   little toward the next one as the vertical speed changes, her centre of mass where it is when she stands.
2. **Transition.** When the state changes, or a generator goes over to another pose by itself, the turn of each joint
   from the new pose to the last one drawn is taken once, the short way, and fades. How long that takes is in
   `TransitionTimes`; a long way takes longer. No joint is ever drawn faster than 23 m/s against her box.
3. **Placement.** The pose is turned about her own axis and in the plane of play, and put over the box.

Whoever draws both ways (the game's `BatterTuning::layered`) keeps the generators running either way: they tell
the body about climbs, and the layers start from what they pose.

Tests: `engine.layers.*` (each part by itself) and `game.layered.*` (in play).
