# procgen/buildings

Buildings cast in one piece. The designer draws plain rectangles, one per room; this module turns
every group of touching rectangles into one monolithic mass with the rooms hollowed out of it, and
draws it in depth in the level's oblique view.

| Header | Gives you |
| --- | --- |
| `riot/procgen/buildings/buildings.hpp` | `Room` (authored), `Style` (how buildings are cast), `generate` and its `Building`: the exact footprint, the cast outline, the hollows, the partitions and decks rooms share, the floors and the gameplay solid |
| `riot/procgen/buildings/extrusion.hpp` | `extrude`: a building as triangles in draw order (rear walls, faces running back, the front cross-section and its bevel), and the neutral material's shading |

Depends on: `riot::geometry` (and `core`). No SDL, deterministic. Target: `riot::buildings`. Metres,
+X right, +Y down.

## How a building is made

1. **Rooms.** A rectangle's bottom edge is the room's floor, where characters walk. Its other edges
   are the lines of the structure: side walls stand half inside the rectangle, the slab above it
   lies inside its top, and a floor slab lies under a room with nothing under it. So two rooms side
   by side share one partition and two rooms one above the other share one deck.
2. **Footprint.** Rooms that share part of an edge, or overlap, form one building. The outline of
   their rectangles with that structure (`geometry::boxOutlines`) keeps every notch and court: an H
   stays an H. The stretches the rooms share are kept as `Boundary` records.
3. **Casting.** The footprint's corners are rounded by the size of their rooms (`geometry::cornerCurve`),
   concave ones filled with coves as if poured in one piece. Free faces bow out gently between the
   partitions and decks behind them, so the joints read as waists, as in a honeycomb; never into a
   neighbour, a notch or a court.
4. **Hollows.** Each room's rectangle less its structure is hollowed out, with coves at the floor and
   haunches under the ceiling that follow the rounded corner outside them, so every wall keeps its
   thickness. The floor stays flat at the height drawn.
5. **Depth** (`extrude`). The cast section is extruded back `Style::depthM`, drawn higher by the
   view's rise: the hollows' rear walls, the faces running back that the eye sees from above, the
   front cross-section (no front wall) and a bevel along its edges.

What a player collides with is exact and does not depend on the casting: `Building::floors` and
`Building::solid`.

## Example

```cpp
#include "riot/procgen/buildings/extrusion.hpp"

std::vector<riot::buildings::Room> rooms{
    {u"hall", {.left = 0, .right = 12, .top = -5, .bottom = 0}},
    {u"store", {.left = 12, .right = 18, .top = -3, .bottom = 0}},
    {u"loft", {.left = 0, .right = 6, .top = -9, .bottom = -5}},
};
riot::buildings::Style style;                                  // 0.5 m walls
auto built = riot::buildings::generate(rooms, style);          // one building of three rooms
auto mesh = riot::buildings::extrude(built, style, riot::Perspective{});
for (const auto& v : mesh.vertices) {                          // three per triangle, back to front
    auto rgb = riot::buildings::neutralColour(v, {-.39f, -.84f, .37f});
}
```
