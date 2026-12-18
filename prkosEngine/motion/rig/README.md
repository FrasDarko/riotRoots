# motion/rig

Skeletons of any shape: bones in a hierarchy, joints with limited degrees of freedom, poses, forward
kinematics and two-bone inverse kinematics. It knows no particular creature — the humanoid is
[`motion/biped`](../biped/README.md), and anything else with joints describes itself the same way.

| Header | Gives you |
| --- | --- |
| `prkos/motion/rig/skeleton.hpp` | `SkeletonSpec` (the description: midline and right side, the left is mirrored), `Skeleton`, joint parameters and limits: `paramsToQuat`, `quatToParams`, `clampParams`, `clampQuat` |
| `prkos/motion/rig/pose.hpp` | `Pose` (joint parameters or direct rotations, root, yaw, spins), `solve` → `Solved` (bones, named points, attachments, centre of mass) |
| `prkos/motion/rig/ik.hpp` | `twoBone` (joint rotations that put a limb's end on a target), `orient` |

Depends on: `math`. Target: `prkos::rig`.

## Example

```cpp
#include "prkos/motion/rig/ik.hpp"
#include "prkos/motion/rig/pose.hpp"

using namespace prkos::rig;

SkeletonSpec spec;                                         // a hull on two legs
spec.bones.push_back({.name = "hull", .to = {0, 30, 0}, .free = true});
spec.bones.push_back({.name = "thigh", .side = Side::Right, .parent = "hull", .at = {0, 0, 12}, .to = {0, -40, 0}});
spec.bones.push_back({.name = "shank", .side = Side::Right, .parent = "thigh", .at = {0, -40, 0}, .to = {0, -40, 0}});
spec.points.push_back({"sole", "shank", {0, -40, 0}});
Skeleton skeleton(spec);                                   // hull, thigh_R, shank_R, thigh_L, shank_L

Pose pose;
pose.root = {200, 100, 0};
Solved body = solve(skeleton, pose);
int thigh = skeleton.find("thigh_L"), shank = skeleton.find("shank_L");
LimbRotations leg = twoBone(skeleton, body, thigh, shank, /*target=*/{205, 118, 3}, /*pole=*/{1, 0, 0});
pose.setRotation(thigh, leg.upper);
pose.setRotation(shank, leg.lower);
body = solve(skeleton, pose);                              // the left sole is now on the target
```

## Conventions

- **Model frame:** centimetres, X forward, Y up, Z to the body's right. Every bone's rest frame is
  aligned with it; a bone starts at `at` in its parent's frame and ends at `to` in its own.
- **World:** game units, y down, z away from the viewer; `Skeleton::unitsPerCm` scales. Yaw 0 faces
  +x with the body's right side toward the viewer, yaw −180 faces −x.
- **Joint parameters** are `[a, b, t]` in degrees — two swing components and the twist about the
  bone's long axis — combined as `expMap(swing) * twist`. Limits clamp the twist to an interval and the
  swing to an ellipse. A pose may give a joint's rotation directly instead; limits still apply.
- A skeleton has at most 32 bones, 16 named points and 4 attachments, so poses and solved poses are
  plain fixed-size values that cost nothing to copy or keep.

Checked against the animation prototype it was ported from (`engine.rig.reference`).
