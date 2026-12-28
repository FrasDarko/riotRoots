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
| `prkos::buildInfo` | [buildInfo/](buildInfo/) | the engine's version and the number of every component, from git |
| `prkos::core` | [core/](core/) | identifiers, deterministic seeds |
| `prkos::math` | [math/](math/) | vectors, quaternions, easing, springs, two-bone reach, unit curves |
| `prkos::settings` | [settings/](settings/) | files of numbers and switches a designer sets |
| `prkos::collision` | [collision/](collision/) | where the world is solid: queries, surface probes, the occupancy map |
| `prkos::rig` | [motion/rig/](motion/rig/) | skeletons, joint limits, forward and inverse kinematics |
| `prkos::biped` | [motion/biped/](motion/biped/) | a two-legged body and its motion generators |
| `prkos::crawler` | [motion/crawler/](motion/crawler/) | a four-legged walking machine that clings to surfaces |
| `prkos::platformer` | [motion/platformer/](motion/platformer/) | a character's body physics from editable curves |
| `prkos::animator` | [motion/animator/](motion/animator/) | a biped's generators driven by its platformer body |
| `prkos::layers` | [motion/layers/](motion/layers/) | a biped's pose put together from layers, each with a driver of its own |
| `prkos::profile` | [motion/profile/](motion/profile/) | what a character can do, measured: the file between a workbench and a level editor |
| `prkos::ballistics` | [motion/ballistics/](motion/ballistics/) | thrown and struck things: flight, bounces, paths |
| `prkos::schrodinger` | [schrodinger/](schrodinger/) | physics: moving bodies, what they meet, the laws of impact |
| `prkos::strike` | [strike/](strike/) | a swept striker against round and capsule targets |
| `prkos::input` | [input/](input/) | actions, bindings and device states |
| `prkos::model` | [model/](model/) | skinned 3D models and the GLB loader |
| `prkos::construction` | [procgen/construction/](procgen/construction/) | shared procedural surfaces, materials and side projections |
| `prkos::figures` | [procgen/figures/](procgen/figures/) | generated character models |
| `prkos::character` | [character/](character/) | models that follow a pose; skins on disk |
| `prkos::geometry` | [geometry/](geometry/) | metric points, curves, polygons, camera |
| `prkos::terrain` | [procgen/terrain/](procgen/terrain/) | rock terrain: geometry, collision, walk lines |
| `prkos::terrainPaint` | [procgen/terrainPaint/](procgen/terrainPaint/) | terrain painted into image tiles on the CPU |
| `prkos::buildings` | [procgen/buildings/](procgen/buildings/) | buildings cast in one piece from drawn rectangles |
| `prkos::terrainContact` | [procgen/terrainContact/](procgen/terrainContact/) | what buildings set into the rock leave where they meet it |
| `prkos::interiors` | [procgen/interiors/](procgen/interiors/) | what stands inside finished buildings, by rules: so far their lights |
| `prkos::lightFixtures` | [procgen/lightFixtures/](procgen/lightFixtures/) | lamps cast into rooms: blown glass held by branches out of the walls |
| `prkos::playground` | [procgen/playground/](procgen/playground/) | test levels laid out in shares of what a character was measured to do |
| `prkos::backdrops` | [procgen/backdrops/](procgen/backdrops/) | pictures of what lies far behind a level |
| `prkos::warren` | [procgen/warren/](procgen/warren/) | levels of buildings grown room by room, over and under the ground, for one character's jumps |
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
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/levelTerrain.hpp"
#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/render/terrainLayer.hpp"
#include "prkos/runtime/buildingScene.hpp"

int main() {
    prkos::platform::VideoSession video;
    prkos::platform::Window window({.title = "My Game"});
    prkos::platform::GraphicsDevice graphics(window.handle());
    prkos::paint::PainterlyRenderer renderer(graphics.gpu(), graphics.renderer(),
                                            prkos::platform::assetRoot());

    // Authored data in, generated world out. No window is needed for these lines.
    const auto level = prkos::LevelDocument::load("assets/levels/examples/set-in-rock.json");
    const auto terrain = prkos::generateTerrain(*level.terrain, prkos::TerrainDetail::Full, nullptr,
                                                level.perspective, level.contentBounds());
    const auto built = prkos::castBuildings(level, terrain);
    const prkos::BuiltGround ground(terrain->ground, built);       // what characters meet

    // What is drawn is prepared once per level change.
    const auto buildings = prkos::paint::prepareBuildingScene(level, built, terrain.get(), ground.walks);
    prkos::paint::TerrainLayer rock(graphics.gpu(), prkos::platform::assetRoot());
    rock.show({terrain, &terrain->scene}, {.origin = {terrain->extent.left, terrain->extent.top}},
              buildings.contact);

    prkos::Camera camera;
    for (bool running = true; running;) {
        // ... handle SDL events, move the camera ...
        rock.prepare(camera, window.viewport());
        prkos::paint::Backdrop backdrop{.rock = rock.quads()};
        buildings.show(backdrop);
        renderer.draw(camera, window.viewport(), {}, false, backdrop); // every frame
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
