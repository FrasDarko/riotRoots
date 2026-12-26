# platformer

The body of a platformer character: a box that runs, walks, jumps, double jumps, slides down walls and
pushes off them, climbs steep ground, slides and flies down slopes, crouches and flips, against any
level that answers "is this point solid". It knows no device and no animation: it takes what is asked
of it as an `Intent` and exposes everything an animation needs in its state.

| Header | Gives you |
| --- | --- |
| `prkos/motion/platformer/step.hpp` | `step`: one fixed step of the body; `Intent`, `Level`, `place`, `boxHits`; the climb's cycle and what its pose reports (`climbCycle`, `reportClimbPose`) |
| `prkos/motion/platformer/body.hpp` | `Body`: the plain, copyable state between two steps |
| `prkos/motion/platformer/model.hpp` | `Model`: parameters and curves of one kind of character; `jumpSummary` |
| `prkos/motion/platformer/params.hpp` | `Params`: every speed, time and angle, with defaults; `paramSliders` (keys, labels, ranges, units for a tool); `crouchDepthForHeight` |
| `prkos/motion/platformer/speedCurve.hpp` | `SpeedCurves`: the ground speed over time for run and walk, as editable Béziers; presets; the live point |
| `prkos/motion/platformer/jumpCurve.hpp` | `JumpCurves`, `JumpState`: a jump's height over time as editable Béziers, released early, bumped; presets; `simulate` |
| `prkos/motion/platformer/climbRhythm.hpp` | `ClimbRhythm`: the climb's speed as a push per step, its mean and integral; presets |
| `prkos/motion/platformer/curvePreset.hpp` | `CurvePreset`: a named shape for a curve editor's button |

Depends on: `prkos::math`, `prkos::collision`. Target: `prkos::platformer`.

## Example

```cpp
#include "prkos/motion/platformer/step.hpp"

using namespace prkos::platformer;

Model model;                                             // the tuned defaults; a tool edits it
Level level{solid, {0, 0, levelWidth, levelHeight}};     // solid: a SolidMap, a collider, a lambda
auto walkCycle = [&](double metresPerSecond) { return WalkCycle{/* the animation's walk at that speed */}; };

Body body;
place(body, model.params, level, {60, 559});

Intent intent;                                           // filled by the input layer, not by keys here
intent.move = 1;
intent.jumpHeld = jumpDown;
intent.jumpPressed = jumpWentDown;
for (accumulator += frameSeconds; accumulator >= fixedStepSeconds; accumulator -= fixedStepSeconds) {
    step(body, fixedStepSeconds, intent, level, model, walkCycle);
    intent.jumpPressed = intent.aerialPressed = false;   // an edge counts once
}

Body ahead = body;                                       // predicting: step a copy
for (int i = 0; i < 30; ++i) { step(ahead, fixedStepSeconds, intent, level, model, walkCycle); }
```

## Conventions

- Lengths are game units (1 unit = 4 cm, `unitsPerMetre` = 25), x to the right, y downwards; times
  seconds; angles degrees. Engine levels are metres: the caller converts. The climb's rhythm and the
  walk's cycle speak the rig's units, m/s and cm.
- The rules were tuned at `fixedStepSeconds` (1/120 s). The caller owns the loop, keeps the state
  before the last step if it draws between steps, and notices a body that fell out of the level.
- What the body reads from an animation is explicit: the walk's cycle at a speed (`WalkCycleQuery`,
  asked only while climbing), the climbing pose's findings (`reportClimbPose`), and the limbs' phase at
  the hand-over from a gait to the climb (`Body::climbPhase`). What an animation reads from the body is
  marked "for the animation" in `body.hpp`; two cues are latched until the animation clears them
  (`Body::aerialStarted`, `Body::leftSlopeAtSpeed`).
- Two parameters are the animation's and must agree with it: `Params::crouchBelowSpeed` (the gait's
  switch from the run to the walk) and `Params::wallAheadSeconds` (the longest turn of the aerial off a
  wall).

## Which jump a press is

The first of these that is there; one press is one jump:

1. **From the ground**, or `Params::coyoteSeconds` after walking off it: the jump's curve.
2. **Off a wall** in reach, or `wallCoyoteSeconds` after leaving its reach. A wall is rock within
   `wallReachShare` of the box beside the middle of the body, leaning at most `wallLeanMaxDeg` when its
   roughness is evened out. It gives the side to go to and nothing else.
3. **None yet**: in a fall, with ground or a wall coming within `contactAheadSeconds`, the press waits for it.
   The body finds that out by stepping a copy of itself.
4. **The double jump**, which the ground and every wall in reach give back.
5. **None yet**: the press is remembered for `jumpBufferSeconds`.

Off a wall she faces away from it, and input back to it (or none) takes hold evenly over `wallBackSeconds`.
Jumps in a row off one wall reach 100, 75 and then 50 % of the height; the ground or the wall across makes the
next one whole again. She slides down a wall only in a fall and pressed toward it, facing the room; rising, a
chip in the rock pushes her aside instead of stopping her. `engine.platformer.wall-jump` has these rules.

## Steep ground

| The ground's angle | What the body does |
| --- | --- |
| up to `Params::slideMinDeg` (35) | stands, walks and runs on it |
| from there to `Params::climbMaxDeg` (70) | climbs it when pressed up it (from `climbMinDeg`, 40), slides when pressed or moving down it |
| steeper, overhanging or upright | a wall: never stood on or run up. In the air it is slid down along its lean, with chips of up to 2 units on it; over its top the body falls; where a climb comes to it, it holds on |

The module began as a port of the animation prototype's playground physics and is checked against it:
`engine.platformer.curves` (the three curve laws, every preset), `engine.platformer.ground` and
`engine.platformer.slopes` (key sequences replayed on analytic levels, every state of the body). It parts
from the prototype on ground steeper than 70 degrees, which the prototype stood on and ran up; there
`engine.platformer.faces` has the rules.
