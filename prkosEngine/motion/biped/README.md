# motion/biped

A two-legged body on the generic [rig](../rig/README.md): its measured description, the rules a human
body adds to forward kinematics, and what its hands hold.

| Header | Gives you |
| --- | --- |
| `prkos/motion/biped/body.hpp` | `Bone`, `Point`, `Side`; `BodySpec` (lengths, masses, joint ranges, shape sections) and the built `Body`; `defaultBodySpec()`; items: `hold`, `release`, `Body::held`; `fingerTip` |
| `prkos/motion/biped/pose.hpp` | `Pose`, `solve` (shoulder rhythm, cheat toward the viewer, fingertips), `grounded`, the named test poses |
| `prkos/motion/biped/selfTest.hpp` | `selfTest()`: checks of proportions, handedness, symmetry and limits, as text a tool can show |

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

Checked against the animation prototype it was ported from (`engine.rig.reference`).
