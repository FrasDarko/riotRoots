# animator

The animation driver of one biped character on a platformer body. `biped` has the generators (idle,
gait, air, wall, slide, roll, cartwheel, slope climb) and the layers (style, swing, look); `platformer`
has the body they follow. This module is the glue between them: from the body's state and cues it decides
which generator poses the character, starts and ends each, hands over between them (ankles, phases,
landings, rolls, the climb's reports back to the body), and lays the style, the swing and the look on top.

It knows no keys, ball, drawing or sound: the swing's aim arrives as an angle, its release delay and the
look target as values, and what happens (a strike, a contact, a landing) is returned as events.

| Header | Gives you |
| --- | --- |
| `prkos/motion/animator/bipedAnimator.hpp` | `BipedAnimator`: owns every generator's state for one character; `update(Input)` -> `Frame` (pose, move, yaw, swing events, contact, striker's sweep, landing); `Input`, `Overlay`, `Tunings`, `StepBlend`, `Move` |
| `prkos/motion/animator/fixedStep.hpp` | `FixedStepLoop`: accumulate frame time, step the physics body at the fixed step, keep the state before the last step, call the animator |
| `prkos/motion/animator/levelProbes.hpp` | `SurfaceProbe`, `SmoothProbe`, `WallProbe`: the ground, the smoothed slope surface and a wall beside the box, built from a `SolidQuery` |

Depends on: `prkos::math`, `prkos::collision`, `prkos::rig`, `prkos::biped`, `prkos::platformer`.
Target: `prkos::animator`. Units: game units (4 cm), y down, seconds, degrees.

## Per frame, for one character

```cpp
using namespace prkos;
biped::Body rig(biped::defaultBodySpec());
biped::Tuning tuning;  biped::SwingTuning swingTuning;  biped::StyleTuning styleTuning;  biped::LookTuning lookTuning;
animator::BipedAnimator animator(rig, {tuning, swingTuning, styleTuning, lookTuning});   // borrowed, edited live
platformer::Body body;  platformer::Model model;  animator::FixedStepLoop loop;
platformer::place(body, model.params, level, spawn);  loop.reset(body);
// each drawn frame:
platformer::Intent intent;                  // from keys: move, walk, jumpHeld, jumpPressed (edge), crouch, aerialPressed (edge)
animator::Overlay overlay;                  // swing.held / aim / mode / chargeSeconds / speed / delaySeconds, lookTarget, styleLevel
const animator::Frame& frame = loop.advance(body, animator, level, model, frameSeconds, intent, overlay);
draw(frame.pose, frame.yawDeg);             // frame.solved is the pose solved with the overlay's cheat
```

A game with N characters makes N animators, N loops and N bodies; nothing is static or global. Without
the loop (a tool that steps the body itself) fill `StepBlend` (the state before the last step and how far
the frame is between steps) and call `BipedAnimator::update` directly. `update` only
reads the body. It remembers which cues it has followed (`Body::aerialCount`, `Body::slopeLeaveCount`), so a
second animator can follow the same body; one made while the body is under way is told what is over
(`skipCues`). After the update of the animator in charge call `takeClimbPhase`, as the loop does: a climb's
rhythm goes on from the gait's phase. `walkCycle(speed)` is the gait the body asks for while climbing
(pass it to `platformer::step`; the loop does). `Frame::support` says which feet stand and which hands hold in the
pose, for whoever moves the body after it and has to keep them there (`prkos::layers`).

## The moves and what starts and ends each

| `Move` | Starts | Ends |
| --- | --- | --- |
| `Idle` | at rest; from a stop, a landing without speed, the end of a wall, climb, slide or roll | speed over 0.6 m/s on the ground (to `Gait`); leaving the ground (to `Air`); slide or climb starts |
| `Gait` | speed over 0.6 m/s; a landing with speed; out of a roll, climb, slide or aerial moving | below 0.3 m/s on the ground (to `Idle`, the feet stepping to their places); leaving the ground |
| `Air` | a jump at once, a fall after 0.06 s off the ground; after a wall, aerial or climb | landing: a roll when the drop is `rollFromDropMetres` and the speed forward, else `Gait` or `Idle` with the legs absorbing it |
| `Wall` | `Body::wallSliding` in the air | a wall jump or letting go (`Air`), the ground (`Idle`) |
| `Slide` | `Body::slide` on the ground, from idle or gait | the slope ends (`Gait` or `Idle`); a jump |
| `Roll` | a hard forward landing; leaving a slope at speed (`leftSlopeAtSpeed`, which rolls on down the slope) | the roll's end: `Gait`, `Idle` or, on a slope, `Slide` or the next roll |
| `Cartwheel` | `Body::aerialStarted` (the front aerial, or backward off a wall) | the kick foot's landing (`Gait`, `Idle`) or `Air` |
| `Climb` | `Body::climb` on the ground, from any ground generator | the slope's top or pressing down it (`Gait` or `Idle`); a jump |

Pass the walk request alongside the direction in `Input`. `FixedStepLoop` takes both from the intent.
A walk/run change in the same direction keeps the stride phase and transfers weight over 0.16 s
into a walk or 0.19 s into a run. At the top of a climb the new gait takes its support from the last
planted toe. The arms and trunk finish the transition over the first stride.

`Overlay::styleLevel` drives the upper-body springs, knee lift, arm swing, climbing effort and the
load and finish of a strike. Its default is 0.5. The swing is an overlay that runs while the move
is `Idle`, `Gait` or `Air`. In any other move it is cut off
(`SwingEvent::End` with `cut`). The look follows `Overlay::lookTarget` over ~0.15 s in the same moves.

## The pose stays with the body

The generators keep springs, feet and hand-overs of their own and are made for ground a body can stand on.
On other ground (a ledge narrower than a foot, the foot of a wall) one can run away from the body, and what
it leaves goes on into the next. So the driver checks every pose before the style and the swing are laid on
it (`src/sanity.cpp`):

- The pelvis further than 2.2 m from where it is when she stands in the box, or not a number: the generators
  are started afresh and `Frame::restarted` is set. This is the last resort: running and jumping all over
  `rock-gallery` and `set-in-rock-2` never came to it.
- The pelvis moving more than 12 m/s (and 4 cm a frame) in a way the box did not: the jump is taken out and
  comes back in over the next frames (time constant 0.06 s).

## What a game supplies

The body, a `platformer::Level` (solid query and bounds), the model, the tunings, an `Intent` per frame,
and an `Overlay`: the swing's key and aim (an angle: it decides the keys), the strike's release delay
(from the game's timing of a thrown thing), the look target and the style level. Instead of a fixed aim
and delay a game may give `Overlay::swingAimHelp`: called in the update once the move is decided, with
the swing as the last frame left it and this frame's swing input, it returns the aim and the delay (the
game's own aiming at a thing in reach; `swingState()` shows the swing to it between frames). It reads from the
`Frame`: the pose to draw, the move, the swing's events and contact (where, which way, how fast: a hit
test against a thing), the striker's sweep (`StrikerSweep`: the barrel's two segments over the last two
strike frames, to test with `prkos::strike` while `active`), and `landed` and `tookOff` for
sounds.

While `Body::ledge` is set, its fixed-step clock drives the pose. The empty hand reaches for the edge,
the bat trails behind and the knees fold in sequence. The feet clear the lip before she stands.
The pose and the wrist target in `Frame::support` share the same position on the platform.

A game that draws her otherwise than these generators pose her and lays its own strikes and changes on top
(`prkos::layers`) gives what it drew last as `Overlay::drawn`: she lands on the feet she is drawn on, and out of the
air and on a wall a generator begins with its own pose, taking nothing over from the one before. `supportWanted` tells
it what stands and holds (`Frame::support`). The optional `bracedSlide` puts her back to the wall, probes the
surface at the hips, heels and empty left hand, and keeps her right arm free. Such a character also puts its feet where they can stand
(`src/footing.cpp`):

- At rest she stands: on stairs and on slopes up to 47 degrees too, where the body still climbs. On steeper ones she
  holds on.
- A foot is put down whole on its ground: on one step of a stair, not across its edge. Right at an edge she stands
  with one foot on either step.
- After a landing, a stop or a roll the feet step under her one after the other, as soon as the legs have taken the
  landing.
- Over stairs (level ground but for risers no higher than the body steps up) she walks and runs as on the level
  instead of climbing, and a foot that swings stays 3 cm off the ground.

What is drawn then reaches the climb's reports as well, so such a run gets a copy of the body, next to the one that
poses the body itself.

## Tests

`engine.animator.<scenario>` replays recorded runs of the prototype's real `step()` and `animate()` (a
fixture per scenario, `tests/fixtures/motion/animator-*.json`, made by `.local/player-port/traces/animator.js`)
through `FixedStepLoop` and `BipedAnimator` on analytic levels, and compares to 1e-9 the move, the box, the
yaw, the root and some joints every frame, the whole pose every 15th frame and at each change of move, the
swing's events and contacts and the striker's sweep. `engine.animator.probes` compares the level's probes.
In runs that swing, the arms' joints and the bat's points are compared to 2e-4: the arms' coordinate
descent can end on another side of a 1e-9 decision in the two languages (as in `engine.biped.swing`). Where
the animation is meant to part from the prototype (`parted` in the test: a double jump, a pelvis that sank by
30 cm and more in one frame, ground too steep to stand on) the pose is not compared; the pelvis must move
with the box instead. `engine.animator.sanity` runs, jumps and rolls on faces of 72 to 87 degrees, with and
without chips, and checks in every frame that the pose is a number, near the box and without jumps.

`engine.animator.action` checks the solved joints at three style levels. It covers changes of pace,
entering and leaving a climb, a strike interrupted by a climb, the free wrist on an overhead swing,
the second hand on the grip, and the barrel's path and timing at different frame rates. The recorded
comparisons keep the original spring levels with `StyleTuning::actionGain` at zero.
