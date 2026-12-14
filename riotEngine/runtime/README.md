# runtime

The meeting point of the `level` and `render` layers. It turns a generated level into the ordered
list of things the renderer draws. It is the only module that knows about both, which keeps the
renderer usable for data that does not come from a level file.

| Header | Gives you |
| --- | --- |
| `riot/runtime/levelScene.hpp` | `riot::paint::prepareLevelScene`: the draw list of a level, back to front |
| `riot/runtime/doorMotion.hpp` | `riot::paint::DoorMotion`: opens each sliding door while an actor is near it and closes it behind them |

Depends on: `riot::level`, `riot::render`. Target: `riot::runtime`. The umbrella target
`riot::engine` links everything up to here.

## Example

```cpp
#include "riot/runtime/levelScene.hpp"

riot::LevelDocument document = riot::LevelDocument::load("quay.foundry.json");
riot::ConstructionIslands islands;
islands.update(document);

std::vector<riot::paint::Instance> scene;
riot::paint::prepareLevelScene(scene, document, islands); // after every islands.update
riot::paint::DoorMotion doors;
doors.update(scene, {}, 0);                               // after every prepareLevelScene

// every step and frame
const riot::WorldPoint actors[] = {player.position};
doors.update(scene, actors, stepSeconds);                 // doors near an actor slide open
painter.draw(scene, camera, viewport, {});                // see riotEngine/render/README.md
```

The instances share the islands' immutable geometry. A scene prepared again after a small edit
reuses the renderer's meshes for everything that did not change.

The terrain is not part of this list: draw it with `riot::paint::TerrainLayer` before the scene.
