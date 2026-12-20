# level

A level as data, and everything generated from it. A `LevelDocument` holds what the designer decided.
`generateTerrain` and `ConstructionIslands` turn those decisions into rock, structures and rooms.
The results are immutable and cached, so an edit regenerates only what it touched.

| Header | Gives you |
| --- | --- |
| `prkos/level/levelDocument.hpp` | `prkos::LevelDocument`: the level file (load, save, validate, allocate identifiers) |
| `prkos/level/levelTerrain.hpp` | `prkos::TerrainBrief` (the authored terrain), `prkos::generateTerrain` and `prkos::LevelTerrain` (the rock, its collision, its ground survey and the depth at which rooms stand, `frontZ`), `prkos::terrainControls` (the parameters an editor shows; `prkos::terrainCurveControls` those a single curve may set for the rock under it and for the cave it is the floor of, holes and tiers among them, `TerrainBrief::curveParameters`, saved in the curve's `parameters`), `prkos::terrainExtent` (where the generator builds: around the curves, with room for the benches of a tall free end, and under the rest of the level), `prkos::TerrainPiece` (the pieces the rock is generated in: each group of curves whose rock touches in a world of its own, plain ground between them, joined into one terrain; an edit regenerates only the pieces it changes, on several threads). The rock is built for the level's `Perspective` (`LevelDocument::perspective`, saved as `view`) |
| `prkos/level/groundSurvey.hpp` | `prkos::GroundSurvey`: solid regions and walkable lines that structures avoid and stand on, from whichever generator made them |
| `prkos/level/levelBuildings.hpp` | `prkos::castBuildings`: a level's buildings cast in its rock, with the ground lines they meet (`prkos::buildingGround`: the terrain's walking lines as generated, then the drawn paths), as Foundry and the game both cast them |
| `prkos/level/builtGround.hpp` | `prkos::BuiltGround`: what characters meet where buildings are set into the rock: the terrain's walk lines and solid less what the buildings take (`Building::taken`), the buildings' own floors and solid, and the lines the designer drew, kept whole |
| `prkos/level/excavation.hpp` | `prkos::Excavator`: digs the rooms drawn into rock out of the ground, so they stand on the rock under their floor, and digs tunnels so that rooms in rock can be reached |
| `prkos/level/earthworks.hpp` | `prkos::buildEarthworks`: rock laid over the rooms where they meet the terrain (lips over their edges, earth and stones at their feet), as terrain plates drawn after the rooms and standing a little in front of them |
| `prkos/level/constructionIslands.hpp` | `prkos::ConstructionIslands`: the cache of generated structures and rooms, updated per edit |
| `prkos/level/levelDaylight.hpp` | `prkos::LevelDaylight`: the daylight of a level (`prkos/geometry/daylight.hpp`): its rooms (their physical pieces, their rear windows) on the dug ground and its dark caves, worked out again only when they change |
| `prkos/level/spatialSurvey.hpp` | `prkos::SpatialSurvey`: the measured free space, openings and attachment faces of a generated level |

Depends on: `prkos::architecture`, `prkos::terrain` (and through them `structure`, `geometry`,
`core`). No SDL. Target: `prkos::level`. All coordinates are metres, +X right, +Y down.

## Example

Load a level, generate it and find where a character can stand:

```cpp
#include "prkos/level/constructionIslands.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/levelTerrain.hpp"

prkos::LevelDocument document = prkos::LevelDocument::load("assets/levels/examples/rock-gallery.json");

// The rock first (a worker thread is a good place: about 0.1-0.2 s for a 90 x 30 m level); its ground
// reaches under the rest of the level ...
std::shared_ptr<const prkos::LevelTerrain> rock;
if (document.terrain) {
    rock = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr, document.perspective,
                                 document.contentBounds());
}
// ... then the structures, which stand on it and keep out of it.
prkos::ConstructionIslands islands;
islands.update(document, rock ? rock->ground : prkos::GroundSurvey{});

for (const prkos::Path& walk : islands.ground().walks) { /* walkable rock tops, rooms dug in */ }
bool blocked = rock->solid({30, 18}); // exact test against the rock as generated (rooms not dug in)
```

Rooms are drawn over the rock. To make those dug into it look set into the ground, lay rock over
them and draw it after the rooms with a second terrain layer (`prkos::paint::TerrainLayer`, its tiles
as `Backdrop::front`):

```cpp
std::shared_ptr<const prkos::Earthworks> works = prkos::buildEarthworks(*rock, islands);
earthLayer.show({works, &works->scene}, placement); // placed like the terrain
```

To change the level, edit the document and call `update` again. Only the islands whose inputs
changed are generated again, and everything else is shared with the previous result:

```cpp
document.terrain->setParameter("arches", 3);
auto next = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, rock.get());
prkos::UpdateStats stats = islands.update(document, next->ground); // stats.generated, stats.reused
document.save("my-level.json");
```

## Rules

- A document holds decisions only. Anything computable is recomputed when the level is opened.
  Unknown fields from newer or older files are preserved on save.
- Generation is pure: the same document gives the same result on every machine and thread. No
  clocks, no globals.
- A room's shape (`roomEnvelopeV1.shape`: a preset, its parameters or control points) is written
  only when the designer changed it; an automatic one follows the room's purpose and the level's
  seed. Older files that bent single boundaries (`riseM`, `bowM`) open with those bends as a custom
  shape and are saved in the new form.
- A room's frame and infill (`roomEnvelopeV1.frame`, `.infill`) and a tunnel's settings
  (`tunnelsV1`, by the tunnel's identifier: its `geometry`, `frame` and `infill`) are written only
  where they differ from their defaults. Tunnels themselves are derived and never saved; their
  settings outlive them, so a tunnel that is dug again keeps its settings.
- Building rooms, tunnels, platforms and how they are cast (`buildingsV1`: its `rooms` with their
  `windows` and, when off, `terrainMasking`, its `tunnels`, with `windows` too, and `platforms` with their
  points and the settings that differ from their defaults, and the `style` values that differ from their
  defaults, `contactM` among them) are decisions. The buildings themselves (`prkos/procgen/buildings`),
  their openings, windows and supports and what they take of the rock among them, are cast again from them,
  so the terrain is never saved cut. Building tunnels are drawn paths and have nothing to do with the dug
  tunnels of `tunnelsV1`. A window is saved as its rectangle, its kind and the values that differ from that
  kind's; one without a kind is a plain opening.
- `generateTerrain` may run on any thread. `ConstructionIslands` belongs to one thread at a time.
