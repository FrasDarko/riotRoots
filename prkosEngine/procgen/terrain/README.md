# procgen/terrain

Generates rock terrain — mesas, arches, galleries, cap plates, ribs and talus — from a few walk
curves and a seed. Namespace `prkos::terrain`. The designer draws where the player walks; the
generator builds the rock underneath and around it.

The same input gives the same terrain bit for bit on every machine. [DETERMINISM.md](DETERMINISM.md)
explains how that is kept true and must be read before changing anything in `src/`. The module began
as a port of the **terrainGen** JavaScript prototype; comments that mention "the reference" mean that
prototype, which is no longer used (DETERMINISM.md, section 1).

| Header | Gives you |
| --- | --- |
| `prkos/procgen/terrain/layout.hpp` | `layout::Params`, `layout::generate` → `Layout`; point queries `regionAt`, `depthAt`; `PARAM_FIELDS` (the parameter table for editors and files) |
| `prkos/procgen/terrain/build.hpp` | `build(layout, options)` → `Description`; `previewOptions()`; `walkLines` |
| `prkos/procgen/terrain/description.hpp` | `Description` (the result: parts, collision rings, walkable lines), `toJson` / `fromJson`, `Collider` |
| `prkos/procgen/terrain/scene.hpp` | `scene::build(description)` → depth-sorted prisms for a renderer; in the OchreV1 look (`visual.hpp`) also the look, its palette colours and the bedding the painter's pigment follows |
| `prkos/procgen/terrain/contactLayer.hpp` | `contact::Layer`: traces on the rock and loose things on it, as another module found them (`procgen/terrainContact`) and the painter reads them; the generator itself never uses it |
| `prkos/procgen/terrain/merge.hpp` | `merge(pieces, world)`: terrains generated side by side joined into one description, the ground and its walkable line whole across the seams |
| `prkos/procgen/terrain/trace.hpp`, `plates.hpp`, `ribs.hpp`, `strata.hpp` | the layers `build` is made of; needed only to work on the generator |
| `prkos/procgen/terrain/core.hpp`, `jsMath.hpp`, `jsFormat.hpp` | seeded random numbers, noise, ring helpers; the portable arithmetic and number formatting |

Depends on: nothing but the C++ standard library. Target: `prkos::terrain`. Deterministic.

## Units

The generator works in its own **world units** with x to the right and **y downwards**, in a world
that starts at (0, 0). A character of the prototype is 18 × 44 units, so the engine maps
**24 units to one metre**. The level layer does that conversion (`prkos/level/levelTerrain.hpp`);
nothing in this module knows about metres.

## Example

```cpp
#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/scene.hpp"

using namespace prkos::terrain;

// 1. Where the player walks: one curve per level, left to right, in world units.
std::vector<layout::Curve> curves = {
    {{0, 400}, {300, 380}, {700, 250}, {1100, 240}, {1500, 330}, {1800, 400}},   // the ground level
    {{500, 120}, {800, 100}, {1050, 110}},                                        // a level above it
};

// 2. Parameters: the world size, the seed and the character of the rock. Unset ones keep defaults.
layout::Params params;
params.seed = 37;
params.width = 1800;
params.height = 600;
params.ground = 472;      // y of the ground line; everything below it is solid
params.arches = 1.5;      // more arches under the upper levels

// 3. Generate. The layout decides what is rock; `build` traces it into outlines and parts.
const layout::Layout L = layout::generate(curves, params);
const Description terrain = build(L);                          // the complete description
const Description rough = build(L, previewOptions());          // several times faster, while editing

// 4. Use it.
const Collider collider(terrain);
bool blocked = collider.solid(640, 300);                       // exact test against the collision
for (const Polyline& line : terrain.walkable.lines) { /* [x0, y0, x1, y1, ...]: where to stand */ }
const scene::Scene picture = scene::build(terrain);            // for prkos::terrainPaint or any renderer
std::string saved = toJson(terrain);                           // the terrain description as JSON
```

## Size

The features have the size of one stone. Coves, arches, legs and galleries grow with the rock only up
to the size they have on the 10-15 m rock the generator was tuned on, and holes stay near open space:
the sides, the openings and swarms in between. A rock 120 m tall gets more of the same rock, not larger
features or a sponge of holes; a level far above another stands on rock with a cave along the lower
one. At a drop between two cave floors under one level the lower passage rises at 45 degrees to the
upper one, a shaft to fall down, not a wall that closes the upper passage. `SCALE`, `HOLES` and the
`maxH` of the tables in `layout.hpp` hold the limits.

A wall higher than 12.5 m (`TIERS.minDrop`) is not one cliff but a staircase of cliffs 8-13 m high
with walkable benches 2-4 m deep, as tall canyon walls weather back in ledges: a steep part of a curve
takes its benches from the steep part and the level below it, a free end high above the ground from
the ground in front of it (`layout::tierReach` says how far). The top edge stays where the curve has
it, and no bench lies over or under another curve. Two tall walls of one curve facing each other make
a canyon. Every tier has the cap, the cove and the talus of a cliff of the tuned size; its cove stays
in front of the tier above, so the wall widens towards its foot.

## One curve, its own rock

A curve may set its own arches, arch size, legs, cove depth, share of holes and depth of the benches
of its tall walls, and the passage height, ceiling hang and back wall openness of the gallery it is
the floor of (`layout::CurveParams`, the third argument of `layout::generate`): one mesa is a solid
block, the next one stands on arches; a low cave with a closed back wall lies next to an open
arcade. A curve that sets a value of its coves, arches or legs gets all of them from random streams
of its own; its share of holes only scales how far from open space they may lie in its rock
(`holeReach`); `tiers` 0 keeps its tall walls one cliff. Every curve draws its tiers from a stream
of its own, so they do not move when another curve changes, and a gallery whose floor sets a cave
value draws the openings of its back wall from one of its own. The shared ones are placed as if no
curve set anything, so a terrain where none does stays exactly as it was, and changing one curve
leaves the coves, arches and legs of the others where they were. The terrain description carries the
values in `source.curveParams`, only when a curve sets one.

A floor curve's `dark` (0..1) makes its gallery a closed cave without changing any rock: the
description lists the cave's outline in `parts.caves` (only when there is one), and the scene puts
rock behind its back wall (`scene::DEEP_WALL`, prisms of kind `DEEP`) and lights it in the plane of
the level (`scene::CaveLight`): rays from a lattice over the cave find how much of the sky and of the
sun its mouths and shafts let in, so it darkens away from them. The rock in front of the level, cut
away for the view, lets no light in. A gallery whose floor sets no `dark` is an open arcade, as
before.

All functions are pure and keep no state: build different terrains, or the same one, on several
threads at once. Nothing here is fast enough to run per frame — generate after an edit, on a worker
thread, and keep the result (see `docs/PERFORMANCE.md` for the measured times). Inside one build the
large grid loops (erosion, field sampling, the strut frame, body plate bedding) are spread over all
cores with `parallel.hpp`; every cell is written by one thread only and nothing random is drawn
there, so the result is the same on any number of cores.

## The OchreV1 look

`BuildOptions::visual` (`VisualParamsV2`, `visual.hpp`) selects the look of the rock. The default is Legacy,
bit for bit the terrain of the fixtures. OchreV1 (visual version 2) is active only with rib gaps and Voronoi
ribs (`visualV2Active`); then `build` replaces the body's openings by `ribs::voronoiOchre` and records the
look, the level origin and the persistent identity of every curve in `Description::visual`. Collision, walk
lines, layout, arches, galleries and talus do not change.

- **World anchored.** Candidate cells lie on a lattice in the level's world (`ribsOchre.cpp`), the noise is
  evaluated at level metres (`visual::WorldFrame`), the layers of the rock come from the curves
  (`visual::Bedding`). A candidate has the same direction, shape, decision and class in every piece, at every
  resolution and in a preview. Whether its opening is large and deep enough is measured on the build's grid:
  a coarser one than a full build's (a preview) keeps an opening only with a margin (`OchreTable::fullGrid`,
  `coarseInner`), so that it shows the full build's openings, fewer of the small ones, and almost never one
  the full build closes (1077 of 1082 on the seeds 0..19; the others lie where the coarse grid sees the body
  thicker than it is).
- **One decision per cell.** A candidate is kept with a probability from the compactness of the rock at its
  centre (`visual::compactnessAt`) times `OCHRE_GAIN`; closed candidates still bound their neighbours. The
  gain is calibrated on the seeds 0..19 so the openings cover 0.60 of the Legacy area.
- **See-through or blind.** Each kept opening draws once for through (`throughRatio`) and, if blind, for one of
  three depth classes (`Hole::cavity`, `CAVITY_CLASSES`). Raising the ratio changes classes only; raising the
  density keeps the candidates it kept.
- **The cap** (`plates::OchreCap`, `OCHRE_CAP`). The walkable plates keep their flow and their test for rock;
  around them: the joints of the beds below keep off the joints above them (a cut at a change of support
  stays), the cracks between cap plates open to a thin gap with a shaded fill behind it where they rest on
  rock, so do the joints of two runs, and the plate under the start or the end of a jump is cut off at its
  take-off plane with no raised plate within half a metre. `build` hands the walkable lines to
  `plates::build` for it.
- **Peeled patches** (`plates::OchrePeelTable`, `Parts::peels`). `plates::body` shapes sparse, irregular
  patches 0.5 to 4 m across where the old coat of the body has peeled off: candidates on a lattice of the
  level's world (cell channels 71..77, the outline's noise 78), ellipses along the layers grown into the free
  space of the body plates and 0.25 m off the final outline of every opening, never on a walk plate. A patch
  is only a ring, the direction of its sharp edge and its cell: no prism, no collision. The JSON form writes
  `parts.peels` only when there are any, and `merge` moves them with their piece.
- **Visual erosion.** Only the painter wears the body's front face (`terrainPaint`, `ochre::ErosionTable`,
  noise channel 50); the layout's erosion mask, the outline, the collision and the walk lines stay as they
  are. The scene hands it the walk lines (`scene::Scene::walk`), where the wear is 0.

`engine.terrain.ochre` checks the area ratio, the see-through share, the controls, that collision and walk
lines match Legacy and that a preview's openings are the full build's, of the same class;
`engine.terrain.ochre-plates` the cap; `engine.terrain.ochre-erosion` the peeled patches (size, clearance,
density, JSON, merge) and the visual erosion; `engine.terrain.visual` the noise, bedding, compactness and the
description.

## Tests

`ctest -R engine.terrain` runs every layer against fixtures in `prkosEngine/tests/fixtures/terrain`:

| Test | Proves |
| --- | --- |
| `engine.terrain.core`, `.math` | random numbers, noise and every math function give their fixed values bit for bit |
| `engine.terrain.trace`, `.plates`, `.ribs`, `.strata` | each layer alone, on the golden layouts and on edge cases |
| `engine.terrain.description` | the JSON form round-trips; the collider and the scene order match |
| `engine.terrain.golden` | the whole generator for eight golden cases (one 25 m tall), section by section |
| `engine.terrain.pipeline` | the whole generator for 21 further inputs: previews, options, rib styles, other world sizes |
| `engine.terrain.scale` | rock 25 to 120 m tall keeps coves, arches, legs and galleries of the tuned size and tafoni near open space (SCALE in `layout.hpp`) |
| `engine.terrain.curve-params` | a curve's own parameters shape only the rock under it; the other curves keep theirs exactly (CurveParams in `layout.hpp`) |
| `engine.terrain.caves` | a drop between two cave floors opens a shaft; a floor curve's passage, ceiling and back wall are its own and leave the other galleries as they are; `dark` makes a closed cave, rock behind its back wall, darker away from its mouths, and changes no rock |
| `engine.terrain.visual`, `.ochre`, `.ochre-plates`, `.ochre-erosion` | the OchreV1 foundation, its openings, its cap and its weathering (see above) |
| `engine.terrain.merge` | terrains side by side join into one: their parts moved, their curves numbered across them, one ground outline and one walkable line over every seam |
| `engine.terrain.tiers` | a wall above `TIERS.minDrop` is a staircase with flat, walkable benches within its room, its top edge on the curve, never over another curve; a canyon keeps its floor (TIERS in `layout.hpp`) |

A failing test means the terrain changed. If that was not the intent, find the cause (DETERMINISM.md,
section 5); if it was, rewrite the fixtures with `cmake --build --preset release --target
update-terrain-fixtures` and review the diff (section 4).
