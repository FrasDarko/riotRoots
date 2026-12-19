# runtime

The meeting point of the `level` and `render` layers. It turns a generated level into the ordered
list of things the renderer draws. It is the only module that knows about both, which keeps the
renderer usable for data that does not come from a level file.

| Header | Gives you |
| --- | --- |
| `prkos/runtime/levelScene.hpp` | `prkos::paint::prepareLevelScene`: the draw list of a level, back to front |
| `prkos/runtime/buildingScene.hpp` | `prkos::paint::prepareBuildingScene`: the buildings of a level (`prkos::castBuildings`) as the renderer draws them: their triangles in front of the rock and behind it, what they take of the rock, their material and what they leave on the rock |

Depends on: `prkos::level`, `prkos::render`, `prkos::terrainContact`. Target: `prkos::runtime`. The umbrella target
`prkos::engine` links everything up to here.

## Example

```cpp
#include "prkos/runtime/levelScene.hpp"

prkos::LevelDocument document = prkos::LevelDocument::load("quay.foundry.json");
prkos::ConstructionIslands islands;
islands.update(document);

std::vector<prkos::paint::Instance> scene;
prkos::paint::prepareLevelScene(scene, document, islands); // after every islands.update
painter.draw(scene, camera, viewport, {});                // see prkosEngine/render/README.md
```

The instances share the islands' immutable geometry. A scene prepared again after a small edit
reuses the renderer's meshes for everything that did not change.

The terrain is not part of this list: prepare it with `prkos::paint::TerrainLayer` and pass its tiles
to the same draw (`prkos::paint::Backdrop`). Neither are the buildings, prepared once when the level loads:

```cpp
#include "prkos/runtime/buildingScene.hpp"

const auto built = prkos::castBuildings(document, terrain);
const prkos::BuiltGround ground(islands.ground(), built, document.authored.paths);
const auto buildings = prkos::paint::prepareBuildingScene(document, built, terrain.get(), ground.walks);
terrainLayer.show({terrain, &terrain->scene}, placement, buildings.contact); // their traces on the rock

prkos::paint::Backdrop backdrop{terrainLayer.quads()};                       // every frame
buildings.show(backdrop);
painter.draw(scene, camera, viewport, {}, false, backdrop);
```
