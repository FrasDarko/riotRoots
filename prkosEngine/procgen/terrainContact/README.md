# procgen/terrainContact

What buildings leave on the rock they are set into, and on themselves: traces of the excavation and of
erosion, sediment, minerals, rock broken to pieces at the cut, heaps and stones. Namespace
`prkos::terrainContact`.

It is derived, like the cut itself, and made last: the input is the finished scene of the rock and the
finished buildings, and neither is changed. Collision, walking lines, supports, profile E and the
terrain's description never see it. Without it (`Settings::version` 0, or no contact) the picture is the
one there was before, byte for byte.

| Header | Gives you |
| --- | --- |
| `prkos/procgen/terrainContact/terrainContact.hpp` | `build(Input, Settings)` → `TerrainContact`: the layer the painter reads, what settles on the buildings, the joints (`Piece`), what was refused and why (`Rejection`), and `Stats` |
| `prkos/procgen/terrainContact/shell.hpp` | `refineShell(mesh, contact)`: the buildings' mesh cut finer where something has settled, with the minerals and the sediment at every corner |
| `prkos/procgen/terrainContact/traces.hpp` | the numbers: the kinds of joint and their weights, the noise and the formulas of every channel, how hard the rock breaks and how high sediment stands, and their limits |

Internal: `src/region.hpp` (points and fast areas), `src/distanceField.hpp` (distances along a surface),
`src/model.hpp` (everything measured once for the level), `src/joints.cpp` (the joints, their gaps and how
the rock breaks along them), `src/fracture.hpp` (the pieces), `src/strip.hpp` and `src/block.cpp` (the
surfaces of one block), `src/loose.cpp` (heaps and stones), `src/facets.hpp` (flat triangles), `src/shell.cpp`.

Depends on: `prkos::terrain`, `prkos::buildings`, `prkos::geometry`, `prkos::core`. No SDL, deterministic,
any number of threads. Target: `prkos::terrainContact`. Metres of the level, +X right, +Y down, depth
behind the buildings' front.

The data the painter needs (`terrain::contact::Layer`) is declared in
`prkos/procgen/terrain/contactLayer.hpp`, so that `terrainPaint` need not know buildings.

## How it is made

1. **Joints** (`joints.cpp`). The envelopes of the buildings (`Building::cut`) are walked in steps of
   25 mm. Where rock lies against a step, its face and the step share a joint at the depth of that face.
   Rock whose outline only coincides in the picture, seams under other rock, edges inside a building and
   openings with no shell have none. Supports have theirs where a rib enters the rock.
2. **Amounts.** Every step gets its I, E and M from the formulas of `traces.hpp`. The gate leaves gaps
   along a joint. The rare joint longer than 4 m that it would leave with none at all gets one where the
   gate is narrowest (`openGaps`); every other joint is as the formulas give it.
3. **Force.** How hard the rock breaks at a step (`Piece::force`), from a noise metres wide: torn stretches
   take turns with stretches that stay whole. It sets how far the rock is in pieces (0.40–1.50 m), how far
   the pieces are gone (up to 0.25–0.50 m by the kind of joint) and how deep the hollow may go (0.95 m at
   most, never more than 60 % of the rock behind the face).
4. **Pieces** (`fracture.cpp`). The pattern is cells of about 1.1 × 0.7 m on a lattice fixed in the level,
   stretched along the rock's plates. Near a joint a cell is split across its length again and again, down to
   pieces of about 17 cm at the joint and 60 cm at the edge of the zone, so the rock grows finer towards the
   building. A piece is whole, loosened (a front of its own, set back and tilted) or gone (the rock behind it
   shows). What is gone is said in `Block::gone`; the scene keeps the face. Pieces may run over the outline
   of the face: the painter ends them there.
5. **Surfaces** (`block.cpp`). Every face of the rock and every side that looks up carries a map or a
   strip of 25 mm texels: the three masks and sediment. Distances run along the surface, round corners too,
   not through the air. The shell shows as far in as the rock in front of it is broken.
6. **Loose things** (`loose.cpp`). Sediment is a height over the ground: highest against the rock behind it
   and in the corners where level ground meets something that rises, falling off at 32° at most, nowhere
   further than 1.5 m from the rock, and down to nothing at a drop, an edge or a guard. Its surface is
   marching squares on a grid of 75 mm; a corner that would lie in the rock moves forward until it is out.
   Stones of 12–40 cm lie where the rock near them is torn, at most one in each 32 cm of the level's grid,
   flat on the ground and sunk in the sediment.

The colours of the traces (`Amounts`, `Traces::sediment`) stay within 0.80 m on purpose: what should be seen
from afar is the shape of the rock, not stains.

Every block of 4 × 4 m is made from what lies within 3.4 m of it and keyed by that
(`KeptBlock::key`). `Input::previous` hands over the blocks of an earlier result whose key is the same.
The result is the same bytes with or without it.

## Where only the material changes

- Walkable plates and platforms: their edge is what a character stands on.
- Anchors: the break would take the rock a support bears on.
- Rock that stands in front of a building's front: its edge there is the gameplay plane's.
- Near walking lines, the free space of passages, and supports (`Guarded`).
- Rock narrower than 15 cm or with less than 10 cm to spare behind its face, and rims of openings inside a
  building (minerals only).

## Rules

- Nothing stands inside a wall or the rock by more than 5 mm, nothing hangs over nothing, every triangle
  faces out. Every break has rock behind it. `terrainContactTests.cpp` checks that for twenty seeds of the
  example level.
- A change to a formula or a limit changes every picture with buildings in it: raise `version` in
  `Settings` if an older result must stay available.
- Final geometry that is missing is not guessed: the place is left out and `TerrainContact::skipped`
  says why.

## Looking at it

`build/release/bin/foundry --open assets/levels/examples/set-in-rock.json --contacts joints` draws the
joints by kind with their normals, how far the rock is in pieces (amber) and how far they are gone (white),
and everything that is guarded, and logs what was refused. `--contacts off` gives the picture without it.
