# runtime

The meeting point of the `level` and `render` layers. It turns a generated level into the ordered
list of things the renderer draws. It is the only module that knows about both, which keeps the
renderer usable for data that does not come from a level file.

| Header | Gives you |
| --- | --- |
| `prkos/runtime/levelScene.hpp` | `prkos::paint::prepareLevelScene`: the draw list of a level, back to front |

Depends on: `prkos::level`, `prkos::render`. Target: `prkos::runtime`. The umbrella target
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
to the same draw (`prkos::paint::Backdrop`).
