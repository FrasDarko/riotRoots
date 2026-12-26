# procgen/interiors

What stands inside finished buildings, by rules. So far where their lights hang; what they hang from is not
built yet. Namespace `prkos::interiors`.

Everything is derived: the level names a plan and says what some rooms are for (`interiorsV1`), and the rest
is worked out from the buildings as cast, in milliseconds for hundreds of rooms.

| Header | Gives you |
| --- | --- |
| `prkos/procgen/interiors/survey.hpp` | `survey(Site)` → a `Space` for every room and tunnel: what it is for (`Use`), whether it lies under the ground, its openings, and runs of places along its ceiling, platforms, floor, shafts and roof windows |
| `prkos/procgen/interiors/lightPlan.hpp` | `LightPlan`: the lights and the rules that hang them, read from `assets/lighting/<name>.json` and checked |
| `prkos/procgen/interiors/lightLayout.hpp` | `layOutLights(spaces, plan)` → where each light hangs, with an identifier that stays the same (`hall-03/ceiling/2`) |

`prkos::surveyInteriors` and `prkos::placedLamps` (level/) do both for a level.

Depends on: `prkos::buildings`, `prkos::geometry`, `prkos::core`. No SDL, deterministic. Target:
`prkos::interiors`. Metres of the level, +X right, +Y down.

## Changing how rooms are lit

**The rules** are in `assets/lighting/default.json`. Play with the file itself and press **F9** after each change:

```sh
build/release/bin/seed-and-sprocket --lantern-hall --lighting assets/lighting/default.json
```

A mistake is reported in the log, by the rule and the field, and the lamps stay as they were. Every rule that
fits a room adds its lights; a room that no rule fits stays dark.

| Field of a rule | |
| --- | --- |
| `name`, `light` | its own name; one of the `lights` above |
| `place` | `ceiling`, `platforms`, `rearWall`, `shafts`, `openings`, `roofWindows` (`Place` in `lightPlan.hpp`) |
| `rooms` | which ones: `uses` (`room`, `passage`, `greenhouse`, `powerPlant`), `underGround`, `windowed`, `heightM` and `widthM` as `[from, to]`, and `unlit`, only where the other rules hang nothing; what is not said does not matter |
| `everyM` | how far apart, about; in openings and under platforms none nearer than this to another |
| `leastM` | nothing along what is shorter |
| `offsetM` | under the ceiling, platform or lintel; over the floor or the roof |
| `depthM` | behind the plane characters move in; no further than the rear wall |

| Field of a light | |
| --- | --- |
| `shape` | `point`, `strip` (`lengthM`), `cone` (`openingDeg`, `headingDeg`, 90 down, `intoDepthDeg`) |
| `colour`, `strength`, `reachM`, `radiusM` | as a lamp of the level (level/README.md) |
| `hoodM` | of a cone: a deep hood (1 to 2) keeps its beam's edge sharp in the fog; nothing nearer than that casts a shadow there |
| `fogShare` | how much of it the fog shows, 0 to 1 |

**A new way to place lights** is an entry in `Place`, its name in `src/lightPlan.cpp`, and one function in
`src/lightLayout.cpp` with its line in the table `layOuts`. If it hangs from something the survey does not know
yet, add a run (`Along`) in `src/survey.cpp`.

**A new plan** is another file beside `default.json`; a level names it in `interiorsV1.lighting`.

## Rules

- **Measured on what was cast.** Ceilings are round and platforms cross rooms: nothing is placed by a room's
  rectangle alone.
- **A light that does not fit moves** to the nearest place where it does, within its own share of the run, or is
  left out.
- **Hang it low enough.** The front edge of a ceiling is drawn a third of a metre under it and covers what
  hangs higher: `offsetM` of at least 0.5.
- **What a room is for** is told by its shape: a tunnel or a low, long room is a passage, a room with a roof
  window open to the sky a greenhouse. Only the level can say that one is a power plant.

Tests: `engine.interiors.*` (`prkosEngine/tests/interiorsTests.cpp`), and `game.lantern-hall` for a whole level.
