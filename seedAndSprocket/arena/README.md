# seedAndSprocket/arena — a level as the arena characters play in

Headless, like `play/` (no SDL, no drawing). It turns what the engine generates from a level, the ground
(`prkos::BuiltGround`: the rock's solid regions less what the buildings set into the rock take, the buildings'
own solid, and walkable lines), into a `play::Arena` for a `play::Session`, and decides where characters
start.

| Header | What it is |
| --- | --- |
| `levelArena.hpp` | `LevelArena`: the ground rasterised once into a bitmap of 2 cm cells (two to a game unit, as a course's), its `play::Arena`, the conversion between level metres and game units, and the spawns (`StartOptions`); `levelExtent`: the rectangle a level plays in, its buildings as cast included |
| `outline.hpp` | `playOutline`: the rock's outline made plain for characters, floors kept within 4 cm, walls and ceilings drawn with long lines within 20 cm |

The exact ground is too slow to ask thousands of times a step, so it is filled once by scanlines (a cell is
solid when its centre is inside a region and outside its holes, overlapping regions united; then the cells
the buildings take are cleared and their solid filled, non-zero winding) and probed from the bitmap. Cost:
about 4 ms and 0.8 MiB for a 90 x 30 m level (`rock-gallery`); one bit a cell, so a level of 500 x 100 m
would take about 20 MiB.

A level's lines therefore cost something when it loads, not while it is played: a frame asks the bitmap the
same number of questions however many lines filled it. The rock's outline is made plain before it is filled
(`playOutline`) for another reason: its chips and notches, a few centimetres deep, are ledges a body catches
on as it goes down a wall. What is drawn stays as generated; the buildings' mass is filled as it is cast and
drawn, its curves in cells.

Start rules: the given point dropped onto the ground, else the
start of the first walkable line, else the centre of the top edge dropped onto the ground; the Crawler three
metres beside the batter on the same ground, more batters and Crawlers beside them. `spawnAt` is for a point
chosen while playing (the game's click) and for the level's place `crawler-start`, where the first Crawler starts: the point itself in the air, else the nearest place with room.

```cpp
const prkos::Bounds bounds = arena::levelExtent(document, built);             // built: prkos::castBuildings
arena::LevelArena level(ground, bounds, {.batters = 1, .crawlers = 1});       // ground: a prkos::BuiltGround
play::Session session(level.arena(), tuning, kinds, behaviours, {.batters = 1, .crawlers = 1});
prkos::WorldPoint feet = level.toMetres(session.batter(0).drawnPosition);
```

Tests: `ctest -R game.arena` (holes, edges, spawns, chosen points, the plain outline's tolerances, the bitmap against
`BuiltGround::solid` on the example levels within them, a session standing and running on one, and on
`set-in-rock` a batter running from the room dug into the cliff through the tunnel into the hall, and the same
buildings without the cliff).
