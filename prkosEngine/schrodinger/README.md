# schrodinger

The engine's physics: round bodies that move, what they meet, and what an impact makes of their velocities.
It knows no game: what is a body, what a contact means and how strongly things bounce is the caller's.

| Header | Gives you |
| --- | --- |
| `prkos/schrodinger/stepper.hpp` | `Body`, `Stepper`, `Contact`: one step in time for many bodies, against the level and one another |
| `prkos/schrodinger/impact.hpp` | the laws: `impact` (momentum is kept), `atOneSpeed` (its angles, one speed), `bounced`, `withSpeed` |
| `prkos/schrodinger/disc.hpp` | one or two discs: `discTouches`, `wayOut`, `sweepDisc`, `discsMeet`, `slideDisc` |
| `prkos/schrodinger/aim.hpp` | `aimAt`: which way to send a body so that it meets one that moves |
| `prkos/schrodinger/ricochet.hpp` | `ricochet`: a body in straight flight, mirrored by what it meets for the rest of the step; `facing`: the way a rough surface runs; `freePlace` |
| `prkos/schrodinger/steering.hpp` | `steered`: a body that goes to a place by itself |

Depends on: `prkos::math`, `prkos::collision`. Target: `prkos::schrodinger`.

## Example

```cpp
#include "prkos/schrodinger/impact.hpp"
#include "prkos/schrodinger/stepper.hpp"

using namespace prkos::schrodinger;

Stepper stepper;                                                  // kept: it reuses its memory
std::vector<Body> bodies = ballsOnTheTable();
for (const Contact& c : stepper.step(bodies, 1.0 / 120, level)) { // level: any collision::SolidQuery
    Body& a = bodies[c.body];
    if (c.withLevel()) {
        a.velocity = bounced(a.velocity, c.normal, .8);
        continue;
    }
    Body& b = bodies[std::size_t(c.other)];
    const Impact after = impact({a.velocity, a.mass}, {b.velocity, b.mass}, c.normal);
    a.velocity = after.first;
    b.velocity = after.second;
}
```

## Rules

- **The step finds contacts, the caller answers them.** `Stepper` never changes a velocity at a contact.
- **Nothing is passed through**, however fast: ways are swept, not looked at where they end.
- **One contact a body and step** in `Stepper`: the body stops there and goes on in the next step. `ricochet` goes
  on in the same step.
- **The same input gives the same result**: no clock, no randomness, contacts in a fixed order.
- Units are the caller's. The default `longestStep` suits game units of 4 cm.

## Beside it

`prkos::ballistics` is one ball against a level with rolling, rest and a predicted path, checked against
values recorded from the prototype; it and the particles of `prkos::aether` bounce by `bounced`. `prkos::strike` is a swept striker (a bat) against its targets.
