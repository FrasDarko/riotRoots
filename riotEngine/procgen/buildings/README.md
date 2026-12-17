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
3. **Sides.** The union decides the topology; the rooms decide the character. Every edge of the
   footprint is divided among the rooms whose structure forms it (`Building::sides`), cut where a
   partition or deck reaches it: also where two rooms' roofs run on in one line and the footprint
   shows no corner.
4. **Casting.** Each room's sides swell by its own size: a wide room's roof broad and calm, a tall
   room's walls softly, a narrow connector hardly at all, and never into a neighbour, a notch or a
   court (`Style::cellDefinition` blends this with the whole face swelling as one). Where one room's
   side passes on to the next, walls and roofs draw in to a broad, shallow waist (`jointPinch`), as
   in a honeycomb; a waist is never deeper than the swellings on either side of it rise. Corners are
   circular arcs sized by their own room: a small room almost into a capsule, a hall only at its
   ends, a tall room's top into a dome; concave corners fill with a broad cove by the smaller room.
   `asymmetry` lets each side swell and peak a little differently.
5. **One curve.** Corners, swellings and waists are one control polygon, and one cubic B-spline runs
   through it (`geometry::smoothRing`): its curvature never jumps, so there are no kinks and no short
   straight pieces within a curve. Nothing is smoothed again afterwards.
6. **Hollows.** Each room's rectangle less its structure is hollowed out. Its walls and ceiling follow
   the cast faces outside them a wall's thickness away, so straight walls keep their thickness. Round
   a corner the structure thickens gradually towards the corner's middle, to `1 + cornerThickening`
   walls; where a partition or a deck joins the shell, and in the coves between rooms outside, it
   thickens most. The floor stays flat at the height drawn, its coves no larger than `coveM` asks.
7. **Depth** (`extrude`). The cast section is extruded back `Style::depthM`, drawn higher by the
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
