# math

Vectors, quaternions and the small numeric tools everything that moves is built from. Standard library
only; every function is pure.

| Header | Gives you |
| --- | --- |
| `prkos/math/vector.hpp` | `Vec2`, `Vec3` and their operations |
| `prkos/math/quaternion.hpp` | `Quat`: composition, interpolation, exponential map, swing-twist split |
| `prkos/math/affine.hpp` | `Affine`: rotation, scale and shift in one transform, composed and inverted |
| `prkos/math/easing.hpp` | clamps and easing shapes: smoothstep, minimum jerk, bell, step carry and hump |
| `prkos/math/spring.hpp` | `springStep`: one damped spring step, stable for any frame length |
| `prkos/math/rigidFit.hpp` | `fitRigid2`: the rotation and translation that best take points onto points |
| `prkos/math/twoBone.hpp` | `reachTwoBone`: the geometry of a two-bone limb reaching for a point |
| `prkos/math/oblique.hpp` | `ObliqueProjection`: the side view's projection of things with depth |
| `prkos/math/unitCurve.hpp` | `UnitCurve`: an editable cubic Bézier in the unit square, as a function and its inverse |

Depends on: nothing. Target: `prkos::math`.

## Example

```cpp
#include "prkos/math/quaternion.hpp"
#include "prkos/math/spring.hpp"

using namespace prkos::math;

Quat hip = expMap({0, 0, 0.5});                    // half a radian of flexion
Vec3 knee = rotate(hip, {0, -43.7, 0});            // the thigh's end, in the pelvis frame

Spring lean;                                       // follows a target without a snap
lean = springStep(lean, /*target=*/12.0, /*omega=*/18, /*zeta=*/1, /*dt=*/1.0 / 120);
```

Conventions: quaternions are `[x, y, z, w]`, `a * b` applies `b` first; angles are radians unless a
name says degrees. The numbers are checked against the animation prototype they were ported from
(`engine.math.reference`).
