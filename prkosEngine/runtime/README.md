# runtime

The meeting point of the `level` and `render` layers: it turns buildings and vegetation into what the
renderer draws. It is the only module that knows about both, which keeps the renderer usable for data that
does not come from a level file.

| Header | Gives you |
| --- | --- |
| `prkos/runtime/vegetationScene.hpp` | `prepareVegetation` loads a Nursery assembly, garden or library, binds planting to the remaining rock walks of `BuiltGround` and fits it under the level's solid edges. `VegetationScene::place` follows a camera in metres. Call `VegetationRenderer::upload` on scene replacement and `draw` after each placement. |
| `prkos/runtime/buildingScene.hpp` | `prkos::paint::prepareBuildingScene`: the buildings of a level (`prkos::castBuildings`) as the renderer draws them: their triangles in front of the rock and behind it, what they take of the rock, their material and what they leave on the rock |
| `prkos/runtime/levelLamps.hpp` | `prkos::paint::levelLamps`: the lamps of a level as the renderer takes them, drawn where their depth puts them; `fixtureLamps` and `fixtureLooks`: the light and the looks of those cast into the rooms |

Depends on: `prkos::level`, `prkos::render`, `prkos::terrainContact`. Target: `prkos::runtime`. The umbrella target
`prkos::engine` links everything up to here.

## Example

The buildings are prepared once when the level loads; the rock they stand in is painted by
`prkos::paint::TerrainLayer`, and both go into the same draw (`prkos::paint::Backdrop`):

```cpp
#include "prkos/runtime/buildingScene.hpp"

const auto document = prkos::LevelDocument::load("quay.foundry.json");
const auto terrain = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr,
                                            document.perspective, document.contentBounds());
const auto built = prkos::castBuildings(document, terrain);
const prkos::BuiltGround ground(terrain->ground, built);
const auto buildings = prkos::paint::prepareBuildingScene(document, built, terrain.get(), ground.walks);
terrainLayer.show({terrain, &terrain->scene}, placement, buildings.contact); // their traces on the rock

prkos::paint::Backdrop level{.rock = terrainLayer.quads()};                  // every frame
buildings.show(level);
painter.draw(camera, viewport, {}, false, level);                            // see prkosEngine/render/README.md
```
