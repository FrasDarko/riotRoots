# procgen/terrainContact

What buildings leave on the rock they are set into, and on themselves: traces of the excavation and of
erosion, sediment, minerals, rock broken back at the cut, heaps and stones. Namespace
`prkos::terrainContact`.

It is derived, like the cut itself, and made last: the input is the finished scene of the rock and the
finished buildings, and neither is changed. Collision, walking lines, supports, profile E and the
terrain's description never see it. Without it (`Settings::version` 0, or no contact) the picture is the
one there was before, byte for byte.

| Header | Gives you |
| --- | --- |
| `prkos/procgen/terrainContact/terrainContact.hpp` | `build(Input, Settings)` → `TerrainContact`: the layer the painter reads, what settles on the buildings, the joints (`Piece`), what was refused and why (`Rejection`), and `Stats` |
| `prkos/procgen/terrainContact/shell.hpp` | `refineShell(mesh, contact)`: the buildings' mesh cut finer where something has settled, with the minerals and the sediment at every corner |
| `prkos/procgen/terrainContact/traces.hpp` | the numbers: the kinds of joint and their weights, the noise and the formulas of every channel, the limits of breaks and heaps |

Internal: `src/region.hpp` (points and fast areas), `src/distanceField.hpp` (distances along a surface),
`src/model.hpp` (everything measured once for the level), `src/joints.cpp` (the joints, gaps and breaks),
`src/strip.hpp` and `src/block.cpp` (the surfaces of one block), `src/loose.cpp` (heaps and stones),
`src/shell.cpp`.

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
3. **Breaks.** The edge of the rock moves back by what I and E allow, at most 20 cm and never so far that
   less than 12 cm of rock is left, with a slope of its own down to the joint. Less than 25 mm stays
   material.
4. **Surfaces** (`block.cpp`). Every face of the rock and every side that looks up carries a map or a
   strip of 25 mm texels: the three masks, sediment, and how deep it has broken. Distances run along the
   surface, round corners too, not through the air.
5. **Loose things** (`loose.cpp`). Where sediment exceeds 0.42 it has a height: marching squares between
   the texels, ending at the joint or on the ground. Stones lie where sediment and digging meet, at most
   one in each 16 cm of the level's grid.

Every block of 4 × 4 m is made from what lies within 2.4 m of it and keyed by that
(`KeptBlock::key`). `Input::previous` hands over the blocks of an earlier result whose key is the same.
The result is the same bytes with or without it.

## Where only the material changes

- Walkable plates and platforms: their edge is what a character stands on.
- Anchors: the break would take the rock a support bears on.
- Near walking lines, the free space of passages, and supports (`Guarded`).
- Rock too thin to lose any, and rims of openings inside a building (minerals only).

## Rules

- Nothing stands inside a wall or the rock by more than 5 mm, nothing hangs over nothing, every triangle
  faces out. `terrainContactTests.cpp` checks that for twenty seeds of the example level.
- A change to a formula or a limit changes every picture with buildings in it: raise `version` in
  `Settings` if an older result must stay available.
- Final geometry that is missing is not guessed: the place is left out and `TerrainContact::skipped`
  says why.

## Looking at it

`build/release/bin/foundry --open assets/levels/examples/set-in-rock.json --contacts joints` draws the
joints by kind, their normals and reach, the new edge of the rock and everything that is guarded, and logs
what was refused. `--contacts off` gives the picture without it.
