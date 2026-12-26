# motion/biped

A two-legged body on the generic [rig](../rig/README.md): its measured description, the rules a human
body adds to forward kinematics, and what its hands hold.

| Header | Gives you |
| --- | --- |
| `prkos/motion/biped/body.hpp` | `Bone`, `Point`, `Side`; `BodySpec` (lengths, masses, joint ranges, shape sections) and the built `Body`; `defaultBodySpec()`; items: `hold`, `release`, `Body::held`; `fingerTip` |
| `prkos/motion/biped/pose.hpp` | `Pose`, `solve` (shoulder rhythm, cheat toward the viewer, fingertips), `grounded`, the named test poses, `bindPose` (the A-pose skins are modelled in) |
| `prkos/motion/biped/selfTest.hpp` | `selfTest()`: checks of proportions, handedness, symmetry and limits, as text a tool can show |
| `prkos/motion/biped/tuning.hpp` | `Tuning`: every number the motion generators are tuned by, with its source; `Keyed`, `KeyedRows` |
| `prkos/motion/biped/functionRef.hpp` | `FunctionRef`, a non-owning callback; `GroundQuery`, `PenetrationQuery`, `DepthQuery` |
| `prkos/motion/biped/idle.hpp` | `idle`: standing still - breathing, sway, weight shifts, feet kept or stepping, a stop absorbed, crouching; `idleWeight` |
| `prkos/motion/biped/brake.hpp` | `brakeAt`: a sudden stop absorbed by the legs and the trunk (`Absorption`) |
| `prkos/motion/biped/crouch.hpp` | `crouchShape`: the crouch's lean, drop and bends at `Tuning::crouch.depth` |
| `prkos/motion/biped/bat.hpp` | the bat: `batGrip`, `gripStep` (turning it in the fingers), `batClear` (off the head), `batAim` (aimed while carried) |
| `prkos/motion/biped/props.hpp` | `propFree`: a held thing kept out of an obstacle by the wrist; `WristAngles` |
| `prkos/motion/biped/gait.hpp` | `gait`: walking and running - starts, stops, turns, the walk-run switch, the crouched walk, uneven ground; `gaitStart` (from standing feet or a landing), `gaitCycle` (the walk's rhythm at a speed), `gaitParams` (the stride) |
| `prkos/motion/biped/air.hpp` | `air`: the jump's take-off, flight and reach for the landing, a fall, a wall jump, the double jump's salto; `airStart`, `airDouble`, `spinOf` |
| `prkos/motion/biped/landing.hpp` | `landing` (an impact's depth from its speed), `landAt` (its `Absorption` over time) |
| `prkos/motion/biped/swing.hpp`, `swingTuning.hpp` | the swing, an overlay of what the right hand holds on any pose: `swingUpdate` (the key's state machine and its events), `swingPose`, `swingBat` (the hit segment), `swingStrikePlan` / `swingReleasePlan` / `swingPlanBat` (the strike before it happens), `SwingTuning` |
| `prkos/motion/biped/look.hpp` | `lookAt`: the head turned toward a world point, followed in time (`LookTuning`, `LookState`) |
| `prkos/motion/biped/style.hpp` | `applyStyle`: springs on the upper body (follow-through, succession, exaggeration, hair) over a generator's pose (`StyleTuning`) |
| `prkos/motion/biped/quality.hpp` | `sparc`, `ldlj` (smoothness of a speed profile), `gaitScenario` (the gait over a speed ramp: drift, penetration, pops), `terrainHeightCm` |

Depends on: `math`, `collision`, `rig`. Target: `prkos::biped`.

## Example

```cpp
#include "prkos/motion/biped/pose.hpp"

using namespace prkos::biped;

Body body(defaultBodySpec());                       // 175 cm, 65 kg, a bat in the right hand
Pose pose;
pose.joints = namedPose("stand");
pose.joints[sided(UpperarmR, Side::Left)] = {40, 20, 0};       // flexion, abduction, rotation (degrees)
pose = grounded(body, pose, /*x=*/120, /*floorY=*/300);
Solved her = solve(body, pose, {.cheat = Cheat{10, 20, 25}});
prkos::math::Vec3 batTip = her.attachments[body.attachment("bat")].end;
```

## The body

Every biped has the same 22 bones in the same order — pelvis, three spine segments, neck, head, then
clavicle, upper arm, forearm, hand, thigh, shank, foot and toes of the right side and of the left — so
code names them with the `Bone` enum, and a pose indexed by it fits any biped. What differs between
characters is the `BodySpec`: change its numbers and build another `Body`.

`defaultBodySpec()` is measured, not drawn. Joint centres sit between ANSUR II landmark heights (the
2012 US Army survey, women, predicted at 175 cm stature); segment masses and centres of mass are de
Leva's (1996) female fractions on those lengths; joint ranges follow Soucie et al. (2011) where
measured, with the spine split after White & Panjabi; the clavicle's rhythm is Ludewig et al. (2009).
Limb girths and torso sections are ANSUR II breadths, depths and circumferences. The same sections are
the input of the procedural figure mesh, so the collision spheres used by the motion code and the
drawn body agree.

Items (`"bat"`, `"bottle"`) are described as held in the right hand; `hold` mirrors the grip for the
left. An empty hand gets a fingertip point and a finger curl.

## Motion generators

A generator makes one frame's `Pose` from the body, the `Tuning`, its own state (carried between frames
by the caller) and the frame's input: `Pose idle(const Body&, const Tuning&, IdleState&, const
IdleInput&)`. Generators read no clock and no globals; the same inputs give the same pose. A
default-constructed `Tuning` holds the prototype's numbers under the prototype's names
(`GAIT.batLow.regrip` is `tuning.gait.batLow.regrip`); a character or a tuning tool changes numbers,
not code.

The gait and the air are driven by the physics: each frame the caller passes the collision box's
position and speed (`GaitInput`, `AirInput`), the ground as a `GroundQuery`, and keeps the state
(`GaitState`, `AirState`) and the last pose's `gripK`. On leaving the ground it calls `airStart`; on
landing `landing` once, then `gaitStart` (or the idle) with `landAt`'s absorption as the brake.

Use `StyleTuning::actionLevel(slider)` for the `styleLevel` of `GaitInput`, `SlopeInput` and
`SwingPoseInput`. The gait folds the recovering knee and the climb carries it into the first step.
The standing swing keeps both boots grounded through the wind-up and any wait for a pitch.
The hips rock while the wrists tip the barrel twice per weight shift. The held clock carries
over into the strike so releasing midway through a cycle preserves the current pose.
On release the batter lifts the lead knee, plants that foot before contact and pivots on the rear toe.
A tap takes a smaller step than a full swing. The coil and the wrap around the shoulder fade to zero at the edges of the
active arc. The contact keys set the reach and the barrel angle for both pose and prediction.
An optional `SwingInput::setupSeconds` reserves time for a step or turn before the approach.
The strike plan includes it in `D` alongside any additional wait for the pitch.

What several generators share lives in `src/` (namespace `prkos::biped::detail`):

| Private header | Gives the generators |
| --- | --- |
| `src/common.hpp` | `lerpTable` (by a key, for each table shape), `leanTrunk`, `hash01`, `heldInertia`, `armShare`, `thoraxYaw`, `degToRad` |
| `src/surface.hpp` | `forEachBodySphere` (the body's collision spheres), `groundPen` (their depth under the ground) |
| `src/limbs.hpp` | `kneeDirection`, `footPitch`, `legToTip` (a leg to a shoe-tip target), `armToWrist` (an arm to a wrist target, `ArmMemo`), `descend` (coordinate descent), `layPalm` |
| `src/landingPrediction.hpp` | `predictLanding`: where and when a fall meets the ground |
| `src/propClear.hpp` | `propClear`: `propFree` on an existing solve, against the ground or an obstacle |
| `src/follow.hpp` | `followCritically` (a critically damped spring toward a target, moving or not), `roundHalfUp` (JavaScript's rounding) |
| `src/gaitSetup.hpp` | `modeSetup` (the walk's or the run's setup at a speed, crouched), `mixSetup`, `hermiteKeys` (the swing's curve through its keys) |

## Where it comes from

Ported from the animation prototype (playerMagic, `src/actor/motion.js` at commit b108712) to the
same results within 1e-9 and checked against values recorded from it: the body and its solve
(`engine.rig.reference`), the tuning tables (`engine.biped.tuning`; `tuning.hpp` is generated by
`.local/player-port/tools/tuningHeader.py`), the shared helpers (`engine.biped.helpers`), the bat and
the props (`engine.biped.bat`), the idle (`engine.biped.idle`), the gait (`engine.biped.gait.*`: steady
speeds, loads and the crouch, speed changes, starts, uneven ground) and the air and the landing
(`engine.biped.air.*`), with the prototype's own rules for them. The traces that record the values
are `.local/player-port/traces/biped*.js`.

The prototype's quirks are kept and named where they are: `SLOPE.carry` is given twice in its table
and the number wins (`Tuning::slope.carry`). The gait assumes the bat: for a body without one it skips
the bat's grip and clearance (the prototype throws there).

## The wall slide, the slide, the roll and the aerial

Ported from the same prototype and within 1e-9 of it.

| Header | Gives you |
| --- | --- |
| `prkos/motion/biped/wall.hpp` | `wall`: hanging on a wall - the shoe tips on it, the nearer hand planted (an empty one's palm), the other arm out; `wallStart` (entering from the last pose, a turn left undone); `WallQuery` (a wall's surface x by height) |
| `prkos/motion/biped/slide.hpp` | `slide`: down steep ground on the heels, the arms waving for balance; `slideStart` (from the last pose) |
| `prkos/motion/biped/roll.hpp` | `roll`: a hard landing turned into a forward roll, the feet pinned and set down again; `rollStart` |
| `prkos/motion/biped/cartwheel.hpp` | `cartwheel`: the front aerial, and backward off a wall jump with a half twist, a wall across or ahead; `cartStart` |

The caller starts each on its event and steps it every frame with the box's position (and speed), the
level as callbacks (`GroundQuery`, `WallQuery`) and the dt: `wallStart` on catching a wall, `slideStart`
when the ground under a running body is too steep to stand on, `rollStart` on a landing harder than
`Tuning::roll.h` / `.v`, `cartStart` at the aerial's take-off. The roll and the aerial say when they are
done (`RollState::done`, `CartwheelState::done`), and all four leave the ankles in `feet` for the
generator that follows.

| Private header | Gives the generators |
| --- | --- |
| `src/hermite.hpp` | `hermiteThrough`, `hermiteVec`: a curve through keys of any number of values (the roll's keys; `hermiteKeys` is built on it) |
| `src/wallProps.hpp` | `clearPropsOfObstacle`: what the hands hold kept out of a wall or a slope and, in the picture, off the face |

Tests: `engine.biped.wall.*`, `engine.biped.slide.*`, `engine.biped.roll.*`, `engine.biped.cartwheel.*`
(traces `.local/player-port/traces/biped{Wall,Slide,Roll,Cartwheel}.js`), with the prototype's rules for
the wall slide, the slide and the roll. One difference is kept: a joint a starting pose does not list is
blended from zero here, where the prototype leaves it out of the blend (as in the air).

## The slope

`slope.hpp` ports the prototype's climb on a steep slope: `slopeStart` on entering it from any ground generator
(pass the last pose, `&GaitState` when coming from the gait) and `slope` every frame (`SlopeInput`: box bottom,
side, `GroundQuery`, dt, `SlopeCycle` from the platformer's climb rhythm). `SlopeResult` carries the pose, the
climb share, the ground angle and the ankles for the next generator. A slow climb is the prototype's.
With `Tuning::slope.haste` (2.5 to 6 m/s) it becomes a run up the slope: a foot gets off the ground and comes to rest
on it within a share of its swing (`kickOff`), the arms pump as on the level until the ground is steep enough for the
hands to take hold (`runArms`), a foot goes high enough past a slope's foot (`overBend`), and a standing leg the hips
would have to come down for by more than `runDrop` lets go. With `SlopeInput::inBox` (what
the layered character uses) her hips are over the middle of her box with the legs under them, not back down the slope, go
round a slope's top at the same distance (`Tuning::Slope::InBox`), and a stopped climber's feet stand one above the
other. The angle comes from the physics' average (`SlopeInput::angleDeg`), so
the trunk does not rock with every chip.

Down a slope it is the gait that goes on (`Tuning::Gait::downhill`): shorter steps, set down nearer to her, the hips
lower, and footholds looked for as far down as the ground may fall (`foothold.maxFall`).

The code is the class `detail::SlopeFrame` in `src/slope.cpp`, `src/slopeFeet.cpp`, `src/slopeArms.cpp`
(declared in `src/slopeInternal.hpp`). Differences kept: a bottle in the left hand above 30 degrees uses the
intended carry table (the prototype throws), a body without a bat has no stab (the prototype throws), and
crouch is not read. Tests: `engine.biped.slope.*` (trace `.local/player-port/traces/bipedSlope.js`); two
sequences (`a5right`, `a12left`) are compared at 5e-7 because the prototype itself moves that much for a
1e-13 change of its input.
