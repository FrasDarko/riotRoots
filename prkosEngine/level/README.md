# level

A level as data, and everything generated from it. A `LevelDocument` holds what the designer decided.
`generateTerrain` and `castBuildings` turn those decisions into rock and the buildings set into it.
The results are immutable and take over what an edit did not touch from the ones before them.

| Header | Gives you |
| --- | --- |
| `prkos/level/levelDocument.hpp` | `prkos::LevelDocument`: the level file (load, save, validate, allocate identifiers) |
| `prkos/level/levelTerrain.hpp` | `prkos::TerrainBrief` (the authored terrain), `prkos::generateTerrain` and `prkos::LevelTerrain` (the rock, its collision, its ground survey and the depth at which buildings stand, `frontZ`), `prkos::terrainControls` (the parameters an editor shows; `prkos::terrainCurveControls` those a single curve may set for the rock under it and for the cave it is the floor of, holes and tiers among them, `TerrainBrief::curveParameters`, saved in the curve's `parameters`), `prkos::terrainExtent` (where the generator builds: around the curves, with room for the benches of a tall free end, and under the rest of the level), `prkos::TerrainPiece` (the pieces the rock is generated in: each group of curves whose rock touches in a world of its own, plain ground between them, joined into one terrain; an edit regenerates only the pieces it changes, on several threads). The rock is built for the level's `Perspective` (`LevelDocument::perspective`, saved as `view`) |
| `prkos/level/groundSurvey.hpp` | `prkos::GroundSurvey`: solid regions and the walkable lines on them, from whichever generator made them |
| `prkos/level/levelBuildings.hpp` | `prkos::castBuildings`: a level's buildings cast in its rock, with the ground lines they meet (`prkos::buildingGround`: the terrain's walking lines as generated), as Foundry and the game both cast them |
| `LevelVegetation` in `levelDocument.hpp` | Optional `vegetationV1` settings in a version 3 level. Saves game visibility, a library filename, seed, density, moisture, wind, component switches and clearing rectangles in left, right, top, bottom order. Omitted values take their defaults. |
| `vegetationV1.patches` | Optional version 1 beds. Each stores the final walk ID, plane, x extent, local depth keys, exclusion rectangles, grid choice, style filename and ordered local brush snapshots. A missing list gives an empty planting. Generated pages and meshes stay out of the level. |
| `prkos/level/builtGround.hpp` | `prkos::BuiltGround`: what characters meet where buildings are set into the rock: the terrain's walk lines and solid less what the buildings take (`Building::cut`), the buildings' own floors, and their mass as it is cast and drawn (`Building::section`) |
| `prkos/level/levelDaylight.hpp` | `prkos::LevelDaylight`: the daylight of a level (`prkos/geometry/daylight.hpp`): how much of the sky and the sun reaches its dark caves, worked out again only when the terrain changes |
| `prkos/level/levelInteriors.hpp` | `prkos::surveyInteriors` and `prkos::placedLamps`: the insides of a level's buildings measured, and the lamps its lighting plan hangs in them (`prkos/procgen/interiors`) |
| `prkos/level/levelFixtures.hpp` | `prkos::hangFixtures` and `prkos::fixtureLights`: the lamps a designer had cast into the rooms (`prkos/procgen/lightFixtures`), hung in the buildings, and the light they give |
| `prkos/level/playgroundLevel.hpp` | `prkos::playgroundLevel`: a playground (`prkos/procgen/playground`) as an ordinary level, which keeps nothing of the movement profile it was laid out to |
| `prkos/level/warrenLevel.hpp` | `prkos::warrenLevel`: a warren (`prkos/procgen/warren`) as an ordinary level, with its rock and fog, lit by the default plan |

Depends on: `prkos::buildings`, `prkos::interiors`, `prkos::lightFixtures`, `prkos::playground`, `prkos::warren`, `prkos::terrain` (and through them `geometry`, `core`). No SDL. Target: `prkos::level`. All coordinates are metres, +X right, +Y down.

## Example

Load a level, generate it and find where a character can stand:

```cpp
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/levelTerrain.hpp"

prkos::LevelDocument document = prkos::LevelDocument::load("assets/levels/examples/set-in-rock.json");

// The rock first (a worker thread is a good place: about 0.1-0.2 s for a 90 x 30 m level); its ground
// reaches under the rest of the level ...
std::shared_ptr<const prkos::LevelTerrain> rock;
if (document.terrain) {
    rock = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr, document.perspective,
                                 document.contentBounds());
}
// ... then the buildings, which open onto it and are set into it.
const auto built = prkos::castBuildings(document, rock);
const prkos::BuiltGround ground(rock ? rock->ground : prkos::GroundSurvey{}, built);

for (const prkos::Path& walk : ground.walks) { /* walkable rock tops, then the buildings' floors */ }
bool blocked = ground.solid({30, 18}); // in the rock the buildings leave, or in a building as it is cast
```

To change the level, edit the document and generate again. A terrain takes over the pieces of the one
before it that did not change, and buildings what did not change of theirs (`Surroundings::previous`):

```cpp
document.terrain->setParameter("arches", 3);
auto next = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, rock.get());
document.save("my-level.json");
```

## Rules

- A document holds decisions only. Anything computable is recomputed when the level is opened.
- What a file holds that this version does not know is kept as it was: unknown fields of the level, of its
  terrain and buildings and of the records in them. A record goes by its identifier: with a deleted room
  goes what was said of it, and what has no identifier (an opening, a point) is written anew.
  `LevelDocument::retainedFields` names the fields outside records, and Foundry and the game say so when
  they open such a level. An unknown kind of something that is known (a window, an opening, a
  look) is refused, so that nothing is shown as what it is not.
- `places` are named points (`{"id": "crawler-start", "x": 29.7, "y": -26.5}`); what a name means is the game's to
  know.
- `terrain`, `view`, `places` and `buildingsV1` are written only where they say something. Files made before
  December 2026 also have a `generation` header and a `paths` table: they mean nothing any more and stay
  in those files.
- Generation is pure: the same document gives the same result on every machine and thread. No
  clocks, no globals.
- Building rooms, tunnels, platforms and how they are cast (`buildingsV1`: its `rooms` with their
  `windows`, `inhabitants` (how many creatures live in it, for the game) and, when off, `terrainMasking`,
  its `tunnels`, with `windows` and `inhabitants` too, and `platforms` with their points and the settings that differ from their defaults, and the `style` values that differ from their
  defaults, `contactM` among them) are decisions. The buildings themselves (`prkos/procgen/buildings`),
  their openings, windows and supports and what they take of the rock among them, are cast again from them,
  so the terrain is never saved cut. A window is saved as its rectangle, its kind and the values that differ from that
  kind's; one without a kind is a plain opening.
- `generateTerrain` and `castBuildings` may run on any thread.

## Insides

```json
{"interiorsV1": {"lighting": "default", "rooms": [{"id": "turbine-hall", "use": "powerPlant"}]}}
```

`LevelDocument::interiors` names the plan that lights the insides of the buildings, a file in
`assets/lighting`, and says what a room is for where its shape does not tell it: `room`, `passage`,
`greenhouse` or `powerPlant`. The lamps the plan hangs are derived and never saved; those of the level's own
(`atmosphereV1`) shine besides them. Without a plan there are only those. See
[interiors](../procgen/interiors/README.md).

## Lamps cast into rooms

`LevelDocument::fixtures` (`lightFixturesV1`) holds the recipes of the lamps that hang in the rooms:

```json
{"lightFixturesV1": {"lamps": [
  {"id": "lamp-1", "room": "hall", "type": "castGlass", "generator": 1, "seed": 8245, "supply": "m1",
   "mounts": [{"id": "m1", "side": "left", "at": 0.4}, {"id": "m2", "side": "ceiling", "at": 0.6}],
   "balloons": [{"id": "b1", "contacts": [{"id": "c1"}, {"id": "c2", "mount": "m2", "moveM": {"x": 0.1, "y": 0}}]}],
   "metal": {"colour": "#9A805D", "metallic": 0.18, "roughness": 0.62},
   "glass": {"colour": "#9BAFA6", "roughness": 0.32, "fresnel": 0.13},
   "light": {"on": true, "power": 0.74, "colour": "#FFDB93", "strength": 1}}]}}
```

`glassM`, `beforeWallM`, `shape`, `metal`, `glass`, `light` and what is in them may be left out. A contact without a
`mount` is held by the one whose turn it is. A lamp whose room is gone stays in the file and is not cast. One made by
a later generator is refused, so that it is not shown as another lamp.

## Atmosphere

`LevelDocument::atmosphere` is optional in version 3 files. An untouched record is omitted.
This example shows the top-level property to add to an existing level.

```json
{
  "atmosphereV1": {
    "density": 0.17, "gradient": 0.055, "referenceY": 19,
    "colour": [0.36, 0.45, 0.54], "wind": {"x": 0.13, "y": 0},
    "lamps": [
      {"id": "aqua", "x": 36.4, "y": 20.3, "colour": [0.065, 0.81, 1],
       "strength": 2.9, "radiusM": 0.1, "reachM": 5.1}
    ]
  }
}
```

Use level metres, wind in metres per second and RGB components from 0 to 1. Density ranges
from 0 to 3. A positive gradient increases density below `referenceY`. Each lamp needs an ID
unique across the level and a position. The other fields have defaults. `reachM` limits surface
lighting. Aether uses `radiusM` for the emitting disc and attenuates light through the fog.
`stripLengthM` makes a lamp a horizontal strip with its middle at the position. It lights the surfaces and the
fog from all along it; `strength` belongs to the whole strip and `reachM` counts from its nearest point.
`depthM` hangs it so far behind the plane characters move in (negative: in front of it), and
`"cone": {"openingDeg": 50, "headingDeg": 90, "intoDepthDeg": 30}` lets it shine one way only: 0 to the right,
90 down, turned from there towards the rear walls; `hoodM` sharpens its beam in the fog. A strip has no cone.
`fogShare`, from 0 to 1, is how much of a lamp's light the fog shows. Hang a lamp where the viewer can see it:
one that the edge of a ceiling or a floor covers lies in its shadow. `prkos::paint::levelLamps`
(`prkos/runtime/levelLamps.hpp`) turns the records into what the renderer draws.
Shadow methods, quality, generated silhouettes and simulation state belong to the runtime.
