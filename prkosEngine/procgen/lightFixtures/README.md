# procgen/lightFixtures

Lamps that are cast into the rooms of buildings: blown glass held by metal branches that grow out of the
walls, the ceiling and the floor. Namespace `prkos::lightFixtures`. A lamp is a recipe in the level: its mounts,
its balloons, who holds which, a seed and a shape. Everything else is derived.

| Header | Gives you |
| --- | --- |
| `prkos/procgen/lightFixtures/plan.hpp` | `planLamp(PlanInput)` → `LampPlan`: outlines of the glass, branches with their widths, seats, crossings, and what is wrong |

Depends on: `prkos::buildings`, `prkos::geometry`, `prkos::core`. No SDL, deterministic. Target:
`prkos::lightFixtures`.

## Where the plan comes from

It reproduces a reference written for a canvas of 360 x 260 units. `engine.lightFixtures.reference` holds it to
that reference, twelve lamps to a thousandth of a unit (`prkosEngine/tests/fixtures/lightFixtures`); the names of
the lamps there are the reference's own. The order in which random numbers are drawn is part of it. A change that
is meant to alter the lamps needs a new number of the generator, so that the lamps of older levels stay.

What the reference does not know are `PlanInput::longestGlass`, `leastGlass`, `flare` and `blocked`; left as they
are they change nothing.

## Rules

- **Every balloon alike.** Long or wide glass comes from where its contacts lie, never from a case of its own.
- **Nothing is dropped.** What cannot be built says so in `LampPlan::problems`; the plan still holds every balloon
  and every contact.

Tests: `engine.lightFixtures.*` (`prkosEngine/tests/lightFixtureTests.cpp`).
