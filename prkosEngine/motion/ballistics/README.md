# ballistics

Thrown and struck things: a round projectile's flight, bounces, rolling and rest against a level, the
path it will take, the throw that reaches a point, its speed off a striker, and whether a moving
striker hit it between two frames. A "ball" is any round projectile; the game's first one is a seed pod.

| Header | Gives you |
| --- | --- |
| `prkos/motion/ballistics/ball.hpp` | `BallParams`, `Ball`, `step`, `predictPath`, `pitchVelocity`, `exitSpeed` |
| `prkos/motion/ballistics/sweptHit.hpp` | `sweptSegmentHit`: a segment swept between two frames against a moving round thing |

Depends on: `prkos::math`, `prkos::collision`. Target: `prkos::ballistics`.

## Example

```cpp
#include "prkos/motion/ballistics/ball.hpp"
#include "prkos/motion/ballistics/sweptHit.hpp"

using namespace prkos::ballistics;

BallParams pod;                                       // a baseball by default
pod.radius = 1.5;                                     // 12 cm across, in units of 4 cm
Ball ball = makeBall(from, pitchVelocity(from, to, /*seconds=*/1.0, pod.gravity));
BallPath ahead = predictPath(ball, 8, 1.0 / 120, level, pod, /*maxBounces=*/2);   // to draw its flight

std::vector<Bounce> bounces;                          // reused every step
Vec2 before = ball.position;
step(ball, 1.0 / 120, level, pod, &bounces);
if (auto at = sweptSegmentHit(barrelBefore, barrelNow, before, ball.position, pod.radius + reach)) {
    double speed = exitSpeed(barrelSpeed, incomingSpeed, pod.strikeEfficiency);
    ball.velocity = shotDirection * speed;            // which way is the game's rule
}
```

Lengths are game units (1 unit = 4 cm), y downwards, times seconds; the level is any
`collision::SolidQuery`. The ball meets the level with three points only (its leading point, its lowest
point when falling, its centre), so things thinner than a sub-step (0.4 units) can be passed through.
The swept hit works in the picture plane: project a striker that has depth first
(`math::ObliqueProjection`).

The module is a port of the animation prototype's ball and is checked against it
(`engine.ballistics.reference`).
