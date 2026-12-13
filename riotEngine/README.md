# Riot Engine

A reusable C++20 engine for 2D games whose worlds are generated from a few authored strokes.
It builds on its own and knows nothing about the editor or the game in this workspace.

```cmake
add_subdirectory(riotEngine)
target_link_libraries(my-game PRIVATE riot::engine)     # everything
target_link_libraries(my-tool PRIVATE riot::level)      # or only the head-less layers you need
```

## Layers

Lowest first. A layer may include only layers above it in this list (the exact table is in
[tools/checkLayers.py](../tools/checkLayers.py), explained in
[docs/ARCHITECTURE.md](../docs/ARCHITECTURE.md)).

| Target | Folder | Purpose |
| --- | --- | --- |
| `riot::core` | [core/](core/) | identifiers, deterministic seeds, version |
| `riot::geometry` | [geometry/](geometry/) | metric points, curves, polygons, camera |
| `riot::structure` | [procgen/structure/](procgen/structure/) | organic load-bearing castings |
| `riot::terrain` | [procgen/terrain/](procgen/terrain/) | rock terrain: geometry, collision, walk lines |
| `riot::terrainPaint` | [procgen/terrainPaint/](procgen/terrainPaint/) | terrain painted into image tiles on the CPU |
| `riot::architecture` | [procgen/architecture/](procgen/architecture/) | buildings around authored rooms |
| `riot::level` | [level/](level/) | level document and what is generated from it |
| `riot::render` | [render/](render/) | GPU renderer |
| `riot::runtime` | [runtime/](runtime/) | from a generated level to a drawable scene |
| `riot::platform` | [platform/](platform/) | window, GPU device, asset folder |

Every folder has the same shape:

```
<layer>/
  CMakeLists.txt            one riot_engine_module(...) call naming the layers it uses
  README.md                 purpose and a usage example
  include/riot/<layer>/     public headers — the layer's whole interface
  src/                      implementation and private headers
```

## A complete program

```cpp
#include "riot/level/constructionIslands.hpp"
#include "riot/level/levelDocument.hpp"
#include "riot/platform/graphicsDevice.hpp"
#include "riot/platform/window.hpp"
#include "riot/render/painterlyRenderer.hpp"
#include "riot/runtime/levelScene.hpp"

int main() {
    riot::platform::VideoSession video;
    riot::platform::Window window({.title = "My Game"});
    riot::platform::GraphicsDevice graphics(window.handle());
    riot::paint::PainterlyRenderer renderer(graphics.gpu(), graphics.renderer(),
                                            riot::platform::assetRoot());

    // Authored data in, generated world out. No window is needed for these three lines.
    riot::LevelDocument level = riot::LevelDocument::load("assets/levels/examples/works.json");
    riot::ConstructionIslands islands;
    islands.update(level);

    std::vector<riot::paint::Instance> scene;
    riot::paint::prepareLevelScene(scene, level, islands);      // once per level change

    riot::Camera camera;
    for (bool running = true; running;) {
        // ... handle SDL events, move the camera ...
        renderer.draw(scene, camera, window.viewport(), {});    // every frame
        SDL_RenderPresent(graphics.renderer());
    }
}
```

[riotRoots/](../riotRoots/) is this program grown into a real loop with fixed-step simulation,
background loading and frame-time reporting.

## Tests

`tests/` holds the engine's tests, their fixtures and the golden snapshots of generator output.
They run with `ctest --preset release -R engine`. See
[docs/DEVELOPMENT.md](../docs/DEVELOPMENT.md#tests).
