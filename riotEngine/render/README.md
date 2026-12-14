# render

Draws what the generators produced. It knows nothing about level files: it takes immutable geometry
and a camera, and a different game can feed it its own data.

| Header | Gives you |
| --- | --- |
| `riot/render/painterlyRenderer.hpp` | `riot::paint::PainterlyRenderer`: draws castings and building envelopes with the registered materials on the SDL GPU device. `Instance` is one thing to draw and `Appearance` sets the light and the inspection channel. |
| `riot/render/painterlyMesh.hpp` | the CPU side of that renderer: meshes and material slots, without SDL |
| `riot/render/skinLibrary.hpp` | `riot::paint::SkinLibrary`: editable surface treatments of the architecture, and their PNGs |
| `riot/render/terrainLayer.hpp` | `riot::paint::TerrainLayer`: paints a terrain scene (`riot::terrainPaint`) in tiles on worker threads and draws them |

Depends on: `riot::architecture`, `riot::terrainPaint`, `riot::platform`, SDL3. Target:
`riot::render`. Every class belongs to the thread that owns the SDL renderer. Background work
(material loading, terrain tiles) runs on threads the objects own and join.

## Example

One frame of a game: the rock first, the structures in front of it.

```cpp
#include "riot/render/painterlyRenderer.hpp"
#include "riot/render/terrainLayer.hpp"

riot::paint::PainterlyRenderer painter(device, renderer, riot::platform::assetRoot(),
                                       /*backgroundLoading=*/true);
riot::paint::TerrainLayer terrain(renderer, riot::platform::assetRoot());
terrain.show({rock, &rock->scene},            // keeps the LevelTerrain alive while painting
             {.origin = {rock->brief.area.left, rock->brief.area.top}});

// every frame
SDL_RenderClear(renderer);
terrain.draw(camera, viewport);                     // finished tiles; missing ones are requested
riot::paint::RenderStats stats = painter.draw(scene, camera, viewport, {});
bool finished = !stats.pending && terrain.complete(); // e.g. before taking a screenshot
SDL_RenderPresent(renderer);
```

`scene` is a `std::vector<riot::paint::Instance>`. `riot::runtime` builds it from a level (see
`riotEngine/runtime/README.md`).

A sliding door leaf is an instance of its own (`Instance::door`, `Instance::leaf`), with a small
mesh built once. Opening it changes only `Instance::offset`; the renderer clips it to the doorway,
so the part that has slid into the housing or the threshold disappears. Door frames and leaves use
the skin role `door`.

Rooms are drawn in the level's oblique projection (`riot::Perspective`, `Appearance::perspective`):
a point `d` metres further back is drawn `rise × d` higher (0.4 by default), as the rock is. A
room's front lies `walkFrontM` (a third of a metre on screen) in front of the gameplay plane, as the
front of the rock's walkable plates does, so a room is drawn that much lower than its gameplay
outline and a character stands as deep on a floor as on the rock. Another perspective rebuilds the
room meshes; `sunlight` gives the light the rock is painted with. Each exposed upper edge of a room
(`RoomPiece::tops`) becomes a face running back, lit as a horizontal surface, with the skin role
`deck` inside a room and `roof` outside; these faces are drawn before every front face, from the
lowest up. The rear wall and its window are raised to the room's depth and cut off under the roof
profile, keeping their material in place. A prop's rear row (`RoomPiece::rearRowM`) is drawn
before anything else of its room, raised to its depth, cut off under the floor and between the
walls, and shaded darker and flatter as a frame member behind the gameplay plane is. A room is
drawn after the rooms it stands on (`appendArchitecture`), so what stands on a roof covers the
face running back from it. Behind an open door the rear plane shows the doorway: its floor running
back and the wall past it, in the skin role `recess`. `facadeBounds` gives a building's bounds as
drawn.

## Performance

Nothing is generated in `draw`. Meshes are built once per immutable instance and reused while the
instance is shared. Terrain tiles are painted once per zoom level (about 10 ms for 512² on 16
threads, 48 ms on one) and kept as textures within a memory budget. See `docs/PERFORMANCE.md`.
