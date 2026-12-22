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
input.gravity = 2200;                               // the game's, used in flight
input.jumpHeight = running && jumpPressed ? 60 : 0; // world units, one step per press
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

`Pose::gaze` holds each stalk's lean and extension, the lamp's pitch and yaw and the pupil's swivel.
The fixed step advances a random stream seeded by the spawn location, so copying a state or replaying
a run reproduces the same glances. When moving, the eyes sample the same way as the feet, up to 32
units ahead. The angle to that point and its predicted roll are measured in the body's frame, including
when upside down. These offsets are visual only.

## Running and gripping

The game decides when the run-up is fast enough and requests a jump with `StepInput::jumpHeight`.
A moving crawler on a floor crouches into its last stride, lifts the leading pair of legs and pushes
off with the trailing pair. It keeps its horizontal speed and rises by the requested height under
gravity. Its legs fold on the way up and reach for a landing as it comes down. A request in mid-air,
on a wall or under a ceiling is ignored. Use `letGo` to drop from a wall or ceiling.

Set `Tuning::drive.adaptiveGait` to enable running. The drive samples the connected surface
from the trailing feet through the braking distance. The sampling grid follows the previous
surface tangent so the case can rock independently. A straight incline, wall or ceiling
allows the same speed as a floor. A change of direction shortens the stance and reduces
the approach speed according to curvature and the room left to brake.

On a clear surface `StepInput::profile` can supply a controller's running and braking speeds
for the tick, together with the maximum for the preview. The steering keeps its direction
around corners while the input is held. Without the profile the drive uses acceleration
and braking directly.

`gaitParams` with `GaitOptions::openGround` describes the run. The diagonal pairs separate
into a gallop. The fore pair catches the case after the hind push on a floor. On walls and
ceilings the four legs stagger their exchanges to keep at least one claw planted. Anchors
stay on the level during stance. Swinging feet travel relative to the moving body and
adjust their landings as the drive changes direction.

At a sharp corner, step or gap the legs seek individual holds. Available step length and
swing duration set the speed of a two-foot transfer. A turn or an opening increases the
distance the legs must cover. The rise of the body counts towards its travel for the tick.
A machine that cannot grip vertical surfaces stops before an unsupported drop.

## Units and frames

World lengths are game units of 4 cm, y downwards, z away from the viewer; there are 25 units in a
metre. Model lengths (dimensions, the rig) are centimetres, X toward the body's +x end, Y up, Z to the
right; a model point `m` lies at `position + 0.25 * rotate(rotation, m)`. Times are seconds, angles
radians unless a name says degrees. The level is a 2D profile that is the same at every depth, so a
foot at depth z stands where its drawn point meets the profile.

## Where it comes from

Ported from the animation prototype's `src/crawler/crawler.js` (repository `playerMagic`, commit
b108712): `build`, `gaitParams`, `create`, `place`, `step` and everything they use. Its drawing
(palette, look, projection to the screen) is not here. The original rig and gripping gait are checked by
`engine.crawler.rig`. The recorded runs cover floors, shapes, walls, slabs, stairs and falls.
The two drops with wall grip disabled now check approach, support, stopping and backing away.
`game.play.crawler` exercises the running controller, including its transitions on the practice course.

The following details apply to the gripping gait.

- The drive turns its velocity toward the wanted one at the braking rate only when the wanted speed is
  lower than the present one.
- A step of zero length returns the last pose, also right after `place`; the pose at the new place
  comes with the next step of a positive length.
- `place` puts the body and its feet somewhere else but does not clear every memory of the last walk
  (the bob, the posture's blend, the velocity last wanted, the way it faced). Start a machine that is
  new from a new `State`.

Different from the prototype: the contacts of the case with the level are kept in a fixed array of 32
a step (walking uses up to four), and the way ahead in one of 49 points (`maxWayPoints`); a tuning that
asks for more is cut to it.
