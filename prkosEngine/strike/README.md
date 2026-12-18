# strike

Things that hit things. A **striker** is a straight segment with a thickness that moves over one step
(a bat's barrel, a blade, a tail, a swinging door); a **target** is a round or capsule-shaped thing
that moves over the same step, with an optional depth range and an opaque id. The module finds, for
each target, the first instant of the step at which the striker touches it, and reports when in the
step, where on the striker, the striker's velocity there, the push's normal and the closing speed.

It knows no bats, balls or game rules: a target's id maps back to the caller's thing, and what a
contact does (a ball's way off a bat, a lamp that breaks) is the caller's answer.

| Header | Gives you |
| --- | --- |
| `prkos/strike/strike.hpp` | `Striker`, `StrikerSegment`, `Target`, `TargetShape`, `Contact`; `firstContact`, `findContacts` |

Depends on: `prkos::math`. Target: `prkos::strike`.

## Example

```cpp
#include "prkos/strike/strike.hpp"

using namespace prkos::strike;

Striker bat{.start = {barrelBase0, barrelTip0}, .end = {barrelBase1, barrelTip1},   // world, z = depth
            .radius = 0.83, .stepSeconds = frameSeconds, .projection = {.shearY = 0.4}};
std::array<Target, 2> targets{{
    {.id = podId, .start = podBefore, .end = podNow, .radius = 1.5, .velocity = podVelocity},
    {.id = lampId, .shape = TargetShape::Capsule, .start = lampTop, .end = lampTop, .axis = {0, 12},
     .radius = 2, .depthMin = -15, .depthMax = 15},                   // hit only from near its depth
}};
std::array<Contact, 8> found;
for (const Contact& c : std::span(found).first(findContacts(bat, targets, found))) {
    // c.id, c.fraction (when), c.along (where on the bat), c.strikerVelocity, c.normal, c.closingSpeed
}
```

## Conventions

- The test is in the picture plane: the striker's ends (world x, y down, z away from the viewer) are
  projected with `Striker::projection`, so what it covers on the screen is what it hits, at any depth.
  Targets are given in the picture plane. A target's depth range is checked at the striker's point of
  contact.
- Both move evenly over the step and are tested at `instants` evenly spaced instants, the step's ends
  included (seven by default). The first instant at which the distance is no more than the two radii
  is the contact; something that passes between two instants is missed.
- Deterministic, allocation-free; the caller's units (the games here use 4 cm units, y down) and
  seconds.

The round test is the animation prototype's `sweepHit` (playerMagic `src/playground.js`, commit
b108712), operation for operation; `engine.strike.reference` checks it against the swept hits
recorded from the prototype (the sweeps of `tests/fixtures/motion/ballistics-reference.json`) and
checks the capsule, the depth range, the velocities and the normal by rules of their own.
