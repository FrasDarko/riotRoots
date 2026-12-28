# platformer

The body of a platformer character: a box that runs, walks, jumps, double jumps, slides down walls and
pushes off them, sprints up steep ground, runs, slides and flies down slopes, crouches and flips, against any
level that answers "is this point solid". It knows no device and no animation: it takes what is asked
of it as an `Intent` and exposes everything an animation needs in its state.

| Header | Gives you |
| --- | --- |
| `prkos/motion/platformer/step.hpp` | `step`: one fixed step of the body; `Intent`, `Level`, `place`, `push`, `boxHits`; the climb's cycle (`climbCycle`); how fast a slope is run up (`speedUphill`) |
| `prkos/motion/platformer/body.hpp` | `Body`: the plain, copyable state between two steps |
| `prkos/motion/platformer/model.hpp` | `Model`: parameters and curves of one kind of character; `jumpSummary` |
| `prkos/motion/platformer/params.hpp` | `Params`: every speed, time and angle, with defaults; `paramSliders` (keys, labels, ranges, units for a tool); `crouchDepthForHeight` |
| `prkos/motion/platformer/speedCurve.hpp` | `SpeedCurves`: the ground speed over time for run and walk, as editable Béziers; presets; the live point |
| `prkos/motion/platformer/jumpCurve.hpp` | `JumpCurves`, `JumpState`: a jump's height over time as editable Béziers, released early, bumped; presets; `simulate` |
| `prkos/motion/platformer/climbRhythm.hpp` | `ClimbRhythm`: the climb's steps: a push in each when it is slow, an even run when it is fast; presets |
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
- What the body reads from an animation is explicit: the gait's cycle at a speed (`WalkCycleQuery`,
  asked only while climbing) and the limbs' phase at the hand-over from a gait to the climb
  (`Body::climbPhase`). Where she goes depends on neither the pictures drawn nor their rate. What an animation reads from the body is
  marked "for the animation" in `body.hpp`; its cues are counts that change
  (`Body::aerialCount`, `Body::slopeLeaveCount`, `Body::wallJumpCount`), and it writes none of them.
- Two parameters are the animation's and must agree with it: `Params::crouchBelowSpeed` (the gait's
  switch from the run to the walk) and `Params::wallAheadSeconds` (the longest turn of the aerial off a
  wall).

## Pulling up to a ledge

Set `Intent::grabLedge` while a character may catch a platform. On descent, pushing into its side
checks for a lip up to 1.08 standing heights above the feet. The whole box must clear the route up
and across and have a nearly level top to stand on. A jump that clears the edge lands as usual.

`Body::ledge` records the edge, the starting and standing positions and the time of the pull-up.
The box rises clear of the lip before it crosses it. Releasing the direction finishes the move.
Before the transfer, clearing `grabLedge` or steering away lets go and a jump pushes off the side.
Letting go disables that side until the next ascent or landing.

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

## Slopes

A level is a bitmap, so a slope is a staircase and rough rock is full of chips. The slope of a place is therefore
the average over `Params::slopeReach` (80 cm) either way, never the angle of a point.

| The ground's angle | What the body does |
| --- | --- |
| up to `Params::fullSpeedDeg` (25) | goes as fast across as on the level |
| from there to `Params::climbMaxDeg` (70) | runs up it, the steeper the slower, evenly down to `climbSpeed` (7 m/s along the slope; `speedUphill`). From `climbMinDeg` (20) on this is the climb, with long steps of the legs and on the steepest the hands too; a chip does not end it (`climbKeepDeg`) |
| from `Params::slideMinDeg` (35) on, downwards | slides when pressed or moving down it; off an edge at speed she flies and lands on the slope to go on along it |
| steeper, overhanging or upright | a wall: never stood on or run up. In the air it is slid down along its lean, with chips of up to 2 units on it; over its top the body falls; where a climb comes to it, it holds on |

With no key held she holds on where she is, up to `Params::standsMaxDeg` (47) upright, on steeper ground with
hands and feet, also where she comes down on it. But she does not come to rest under the edge of a slope's top: from
the last step below it on she finishes the climb by herself (`ClimbContact::finishes`) and stands on the top. Nobody
stands on a ridge that falls away steeply on both sides: she slides down the other one. `game.layered.tops` has these
rules.

The box stands on a slope by one corner and goes up it a step at a time. She is drawn on the ground under her
middle, evenly: `Body::drawnBelow`.

The module began as a port of the animation prototype's playground physics and is checked against it:
`engine.platformer.curves` (the three curve laws, every preset), `engine.platformer.ground` and
`engine.platformer.slopes` (key sequences replayed on analytic levels, every state of the body). It parts
from the prototype on every slope, which the prototype climbed at 2 m/s and left again and again on the way down:
the replays are compared up to the slope, and `engine.platformer.hills` has the rules from there on;
`engine.platformer.faces` has those of ground steeper than 70 degrees.
