# crawler

The motion of a crawler: a heavy walking machine on four long sprawled legs that is steered over
floors, up walls, under ceilings and round the ends of slabs, and is carried there by its feet. The
module turns a level's profile, a steering direction and a step of time into a pose: where the body is
and where the joints of each leg are. It draws nothing and knows no keyboard, sound or game rule.

| Header | Gives you |
| --- | --- |
| `prkos/motion/crawler/tuning.hpp` | `Dimensions` (what makes another machine) and `Tuning` (how any of them moves): plain data, one commented member per number |
| `prkos/motion/crawler/rig.hpp` | `build`: the immutable `Rig` of a machine; `gaitParams`: the gait it walks at a speed |
| `prkos/motion/crawler/state.hpp` | `State`: what a machine remembers between steps, a copyable value; `place` |
| `prkos/motion/crawler/pose.hpp` | `Pose` and `LegPose`: the body, the four legs' joints, the gear clock, the way ahead; `neutralPose` (the stance its 3D models are made in) |
| `prkos/motion/crawler/crawler.hpp` | `StepInput` and `step`: one step of the machine |

Depends on: `prkos::math`, `prkos::collision`. Target: `prkos::crawler`.

## Example

```cpp
#include "prkos/motion/crawler/crawler.hpp"

using namespace prkos::crawler;

const Rig rig = build(Dimensions{.size = 1.2});     // once, or again when a number is edited
State state;
place(state, 130, 78);                              // the body's centre, world units

// every fixed step (tested at 1/120 and 1/60 s; more than 0.05 s is taken as 0.05):
StepInput input{.level = solidMap};                 // a lambda or object called as bool(double x, double y)
input.dtSeconds = 1.0 / 120;
input.steerX = stick.x;                             // -1..1 each, y downwards as on the screen
input.steerY = stick.y;
input.letGo = dropHeld;
input.speed = 75;                                   // units per second
input.gravity = 2200;                               // the game's, used while it falls
input.maxFallSpeed = 1100;
const Pose& pose = step(rig, state, input);

for (const LegPose& leg : pose.legs) {
    drawBone(leg.hip, leg.base);                    // coxa
    drawBone(leg.base, leg.knee);                   // femur
    drawBone(leg.knee, leg.ankle);                  // tibia
    drawClaws(leg.foot, leg.contactNormal, leg.grip);
}
```

## What the game feeds it and what it gets back

Each step the game gives the level as a `prkos::collision::SolidQuery`, the steering as two numbers,
whether "let go" is held, the speed and acceleration it is steered at, the projection the scene is
drawn with, its gravity and fastest fall, and the step's length. Steering within 67 degrees of the
body's own direction means "along the surface I am on" and keeps meaning that round a corner while it
is held; any other direction is gone toward as pointed.

The pose holds everything a renderer or a 3D model needs: the body's `position`, `rotation` and
`pitchRad` (its roll in the picture plane), `facingDeg`, the gear clock (`gearTurns`, `gearRate`), the
rider's `seat`, whether it is `attached` or in the `air`, its `speed`, the gait, the way ahead
(`way`, `wayCount`), and for each leg the hip, coxa end, knee, ankle and foot, the surface normal under
the foot, how far the claws are spread (`grip`) and whether the foot stands, swings or hangs.

## Units and frames

World lengths are game units of 4 cm, y downwards, z away from the viewer; there are 25 units in a
metre. Model lengths (dimensions, the rig) are centimetres, X toward the body's +x end, Y up, Z to the
right; a model point `m` lies at `position + 0.25 * rotate(rotation, m)`. Times are seconds, angles
radians unless a name says degrees. The level is a 2D profile that is the same at every depth, so a
foot at depth z stands where its drawn point meets the profile.

## Where it comes from

Ported from the animation prototype's `src/crawler/crawler.js` (repository `playerMagic`, commit
b108712): `build`, `gaitParams`, `create`, `place`, `step` and everything they use. Its drawing
(palette, look, projection to the screen) is not here. The rig and the gait agree with the prototype
bit for bit (`engine.crawler.rig`); the motion agrees to 1e-9 on recorded runs
(`engine.crawler.floor`, `.shapes`, `.walls`, `.slabs`, `.steps`, `.fall`), up to the steps where the
prototype itself is discontinuous. The tests' header in `prkosEngine/tests/motion/crawlerMotionTests.cpp`
says where those are and what is checked after them.

Kept from the prototype as it is:

- The drive turns its velocity toward the wanted one at the braking rate only when the wanted speed is
  lower than the present one. Going at the speed asked, the two are equal but for their rounding, so
  which rate a turn of direction gets (a corner, a reversal) can differ between two runs that differ
  in their last digit. Both rates give a walk that looks right.
- A step of zero length returns the last pose, also right after `place`; the pose at the new place
  comes with the next step of a positive length.
- `place` puts the body and its feet somewhere else but does not clear every memory of the last walk
  (the bob, the posture's blend, the velocity last wanted, the way it faced). Start a machine that is
  new from a new `State`.

Different from the prototype: the contacts of the case with the level are kept in a fixed array of 32
a step (walking uses up to four), and the way ahead in one of 49 points (`maxWayPoints`); a tuning that
asks for more is cut to it.
