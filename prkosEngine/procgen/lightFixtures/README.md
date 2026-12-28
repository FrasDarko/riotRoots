# procgen/lightFixtures

Lamps that are cast into the rooms of buildings: blown glass held by metal branches that grow out of the
walls, the ceiling and the floor. Namespace `prkos::lightFixtures`. A lamp is a recipe in the level: its mounts,
its balloons, who holds which, a seed and a shape. Everything else is derived.

| Header | Gives you |
| --- | --- |
| `prkos/procgen/lightFixtures/lamp.hpp` | `Lamp`: the recipe, with its ranges (`valid()`), its colours and its light; `mountOf()`: who holds a balloon where no hand decided it |
| `prkos/procgen/lightFixtures/casting.hpp` | `castLamps()` → `CastLamp`: the lamps in their real rooms: where the mounts stand, surfaces of wall, metal and glass, where they give light, and what is wrong; `hang()` puts them into `buildings::Building::fittings` |
| `prkos/procgen/lightFixtures/plan.hpp` | `planLamp(PlanInput)` → `LampPlan`: outlines of the glass, branches with their widths, seats, crossings, and what is wrong |
| `prkos/procgen/lightFixtures/sockets.hpp` | `socketsOf()`: named places of a cast lamp (mounts, forks, meetings, contacts) for effects to come; `powerPortOf()`: where its supply lies inside the wall |

Depends on: `prkos::buildings`, `prkos::geometry`, `prkos::core`. No SDL, deterministic. Target:
`prkos::lightFixtures`.

## From a recipe to a cast lamp

```cpp
#include "prkos/procgen/lightFixtures/casting.hpp"

using namespace prkos::lightFixtures;
auto built = prkos::buildings::generate(rooms, style);
auto lamps = castLamps(document.fixtures, built, style, view);     // some 20 ms for each
hang(lamps, built);                                                // prkos::buildings::extrude() draws them
document.fixtures[0].light.power = .3;                             // looks and light cast nothing anew
lamps = castLamps(document.fixtures, built, style, view, lamps);   // and what did not change is taken over
```

1. `src/placing.cpp` finds the wall behind every mount in the building as it is cast, bowed and rounded, and what
   stands in the room. A lamp hangs in one plane between the characters and the rear wall.
2. `src/plan.cpp`, `balloons.cpp`, `branches.cpp` plan it in that plane, in units of an eightieth of a balloon: as thin branches
   and as much glass as the reference has, so that the lamp stays small. What the front edge of a ceiling hides of
   the way down does not count as its length.
3. `src/surfaces.cpp` casts it: branches and seats as one body in the way of a building's supports, lifted over
   the glass where they hold it; every balloon a closed body; a boss of the wall's own material where metal
   comes out of the wall, which ends in the wall without an edge.

## Where the plan comes from

It reproduces a reference written for a canvas of 360 x 260 units. `engine.lightFixtures.reference` holds it to
that reference, twelve lamps to a thousandth of a unit (`prkosEngine/tests/fixtures/lightFixtures`); the names of
the lamps there are the reference's own. The order in which random numbers are drawn is part of it. A change that
is meant to alter the lamps needs a new number of the generator, so that the lamps of older levels stay.

What the reference does not know are `PlanInput::longestGlass`, `leastGlass`, `flare` and `blocked` and
`PlanMount::hidden`; left as they are they change nothing.

## Rules

- **Every balloon alike.** Long or wide glass comes from where its contacts lie, never from a case of its own.
- **Nothing is dropped.** What cannot be built says so in `LampPlan::problems`; the plan still holds every balloon
  and every contact, and it is still cast. Only a mount without a wall leaves the lamp uncast.
- **For the eye only.** Collision, walking lines and openings come from the building without its lamps.
- **Looks are not geometry.** Colours, roughness and light never make a surface anew (`CastLamp::key`).
- **Names, not places.** What a hand decided names its mount; the order of mounts means nothing to it.

Tests: `engine.lightFixtures.*` (`prkosEngine/tests/lightFixtureTests.cpp`), `engine.level.fixtures-*`
(`levelFixturesTests.cpp`).
