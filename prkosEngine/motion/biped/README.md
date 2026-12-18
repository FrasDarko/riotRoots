# motion/biped

A two-legged body on the generic [rig](../rig/README.md): its measured description, the rules a human
body adds to forward kinematics, and what its hands hold.

| Header | Gives you |
| --- | --- |
| `prkos/motion/biped/body.hpp` | `Bone`, `Point`, `Side`; `BodySpec` (lengths, masses, joint ranges, shape sections) and the built `Body`; `defaultBodySpec()`; items: `hold`, `release`, `Body::held`; `fingerTip` |
| `prkos/motion/biped/pose.hpp` | `Pose`, `solve` (shoulder rhythm, cheat toward the viewer, fingertips), `grounded`, the named test poses |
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
the bat's grip and clearance (the prototype throws there). The roll, the wall slide, the slope and
climb, the slide and the cartwheel are not ported yet; their tables are already in `Tuning`.
