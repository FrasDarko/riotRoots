# Prkos Engine

A reusable C++20 engine for 2D games whose worlds are generated from a few authored strokes.
It builds on its own and knows nothing about the editor or the game in this workspace.

```cmake
add_subdirectory(prkosEngine)
target_link_libraries(my-game PRIVATE prkos::engine)     # everything
target_link_libraries(my-tool PRIVATE prkos::level)      # or only the head-less layers you need
```

## Layers

Lowest first. A layer may include only layers above it in this list (the exact table is in
[tools/checkLayers.py](../tools/checkLayers.py), explained in
[docs/ARCHITECTURE.md](../docs/ARCHITECTURE.md)).

| Target | Folder | Purpose |
| --- | --- | --- |
| `prkos::core` | [core/](core/) | identifiers, deterministic seeds, version |
| `prkos::math` | [math/](math/) | vectors, quaternions, easing, springs, two-bone reach, unit curves |
| `prkos::collision` | [collision/](collision/) | where the world is solid: queries, surface probes, the occupancy map |
| `prkos::rig` | [motion/rig/](motion/rig/) | skeletons, joint limits, forward and inverse kinematics |
| `prkos::biped` | [motion/biped/](motion/biped/) | a two-legged body and its motion generators |
| `prkos::crawler` | [motion/crawler/](motion/crawler/) | a four-legged walking machine that clings to surfaces |
| `prkos::platformer` | [motion/platformer/](motion/platformer/) | a character's body physics from editable curves |
| `prkos::animator` | [motion/animator/](motion/animator/) | a biped's generators driven by its platformer body |
| `prkos::ballistics` | [motion/ballistics/](motion/ballistics/) | thrown and struck things: flight, bounces, paths |
| `prkos::strike` | [strike/](strike/) | a swept striker against round and capsule targets |
| `prkos::input` | [input/](input/) | actions, bindings and device states |
| `prkos::model` | [model/](model/) | skinned 3D models and the GLB loader |
| `prkos::figures` | [procgen/figures/](procgen/figures/) | generated character models |
| `prkos::character` | [character/](character/) | models that follow a pose; skins on disk |
| `prkos::geometry` | [geometry/](geometry/) | metric points, curves, polygons, camera |
| `prkos::structure` | [procgen/structure/](procgen/structure/) | organic load-bearing castings |
| `prkos::terrain` | [procgen/terrain/](procgen/terrain/) | rock terrain: geometry, collision, walk lines |
| `prkos::terrainPaint` | [procgen/terrainPaint/](procgen/terrainPaint/) | terrain painted into image tiles on the CPU |
| `prkos::architecture` | [procgen/architecture/](procgen/architecture/) | buildings around authored rooms |
| `prkos::buildings` | [procgen/buildings/](procgen/buildings/) | buildings cast in one piece from drawn rectangles |
| `prkos::terrainContact` | [procgen/terrainContact/](procgen/terrainContact/) | what buildings set into the rock leave where they meet it |
| `prkos::level` | [level/](level/) | level document and what is generated from it |
| `prkos::render` | [render/](render/) | GPU renderer |
| `prkos::runtime` | [runtime/](runtime/) | from a generated level to a drawable scene |
| `prkos::platform` | [platform/](platform/) | window, GPU device, input devices, asset folder |

Every folder has the same shape:

```
<layer>/
  CMakeLists.txt            one prkos_engine_module(...) call naming the layers it uses
  README.md                 purpose and a usage example
  include/prkos/<layer>/     public headers — the layer's whole interface
  src/                      implementation and private headers
```

## A complete program

```cpp
#include "prkos/level/constructionIslands.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/runtime/levelScene.hpp"

int main() {
    prkos::platform::VideoSession video;
    prkos::platform::Window window({.title = "My Game"});
    prkos::platform::GraphicsDevice graphics(window.handle());
    prkos::paint::PainterlyRenderer renderer(graphics.gpu(), graphics.renderer(),
                                            prkos::platform::assetRoot());

    // Authored data in, generated world out. No window is needed for these three lines.
    prkos::LevelDocument level = prkos::LevelDocument::load("assets/levels/examples/set-in-rock.json");
    prkos::ConstructionIslands islands;
    islands.update(level);

    std::vector<prkos::paint::Instance> scene;
    prkos::paint::prepareLevelScene(scene, level, islands);      // once per level change

    prkos::Camera camera;
    for (bool running = true; running;) {
        // ... handle SDL events, move the camera ...
        renderer.draw(scene, camera, window.viewport(), {});    // every frame
        SDL_RenderPresent(graphics.renderer());
    }
}
```

[seedAndSprocket/](../seedAndSprocket/) is this program grown into a real loop with fixed-step simulation,
background loading and frame-time reporting.

## Tests

`tests/` holds the engine's tests, their fixtures and the golden snapshots of generator output.
They run with `ctest --preset release -R engine`. See
[docs/DEVELOPMENT.md](../docs/DEVELOPMENT.md#tests).
