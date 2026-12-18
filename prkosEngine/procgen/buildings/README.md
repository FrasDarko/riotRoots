# procgen/buildings

Buildings cast in one piece. The designer draws plain rectangles, one per room, and lines of points,
one per tunnel; this module turns every group of touching rectangles, with the tunnels that reach
them, into one monolithic mass with the rooms and passages hollowed out of it, partitions and decks
between them and openings through them, and draws it in depth in the level's oblique view.

| Header | Gives you |
| --- | --- |
| `prkos/procgen/buildings/buildings.hpp` | `Room`, `Tunnel` and `Opening` (authored), `Style` (how buildings are cast), `generate` and its `Building`: the exact footprint, the cast outline, the hollows, the partitions and decks rooms share, the tunnels' space, the openings (`Cut`), the floors, the gameplay solid and its cast section |
| `prkos/procgen/buildings/extrusion.hpp` | `extrude`: a building as triangles in draw order (the rear wall, faces running back, the front cross-section and its bevel), and the neutral material's shading |

Internal: `src/casting.hpp` (the control polygon of a cast ring, shared by rooms and tunnels) and
`src/tunnels.hpp` (a tunnel's exact space and structure, and their casting).

Depends on: `prkos::geometry` (and `core`). No SDL, deterministic. Target: `prkos::buildings`. Metres,
+X right, +Y down.

## How a building is made

1. **Rooms.** A rectangle's bottom edge is the room's floor, where characters walk. Its other edges
   are the lines of the structure: side walls stand half inside the rectangle, the slab above it
   lies inside its top, and a floor slab lies under a room with nothing under it. So two rooms side
   by side share one partition and two rooms one above the other share one deck, both
   `Style::partitionM` thick; outer walls, roofs and floor slabs are `wallM`. Rooms drawn over each
   other share one hollow: an open space with no wall through it.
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
6. **Openings** (`Building::openings`), cut exactly from the structure. A passage goes through the
   partition between two rooms that have three quarters of `passageHeightM` in common, from the
   higher of their floors up: no steps, no ramps. A hatch goes through a deck (`autoHatches`, off by
   default). An entrance goes through a room's outer side wall at its floor where ground outside
   meets the floor: the walking lines the caller passes and every building's roofs, within 0.3 m of
   the floor and 1.5 m of the wall; a group of rooms that open into each other with none of those
   gets one where ground lies at most 1.2 m below a floor. No opening leaves a piece of structure
   shorter than half a metre: it runs on to the end instead. All of these are proposals: an
   authored `Opening` at the same place moves, resizes or closes one, and one where nothing is
   proposed adds it, through the roof too. `openingPlaces` lists every place an opening can go,
   for an editor that adds them.
7. **Section.** The solid left (the footprint less the hollows and the open openings) is cast as one
   piece: its outer faces as in steps 4 and 5, the walls and ceilings inside following them a wall's
   thickness away, so straight walls keep their thickness; partitions, decks and floors straight.
   Round a corner the structure thickens gradually towards the corner's middle, to
   `1 + cornerThickening` walls; where a partition or a deck joins the shell, and in the coves
   between rooms outside, it thickens most. The floor stays flat at the height drawn, its coves no
   larger than `coveM` asks, and the edges of openings are rounded by `openingRadiusM`. Each edge of
   the section knows whether it faces into the building.
8. **Tunnels** (`Tunnel`). A line of points is one tunnel: corridors, slopes and shafts alike.
   Each segment is a band of the clear width square to it: above the line where the line is the
   floor (the default: the line is exactly where characters walk, whichever way it was drawn), on
   both sides where it is the centre; a segment steeper than 70° is a shaft round its axis, so a
   corridor turning into a shaft keeps its floor up to the shaft and a corridor leaving a shaft goes
   on along its floor. At every bend a mitre closes the outside; the floor side of a bend is the
   point itself, so floors are never moved. The width may change from point to point, evenly. The
   structure is the wall's thickness outside the band (`geometry::combine` joins the pieces exactly,
   keeping on every edge which tunnel, segment and side it came from). Cast, a bend is round inside
   by `Tunnel::cornerRadiusM`, concentric outside, the structure thickening towards the bend's middle
   as round a room's corner; floors stay exactly as drawn with a cove where a wall rises. Tunnels that
   cross join their spaces (`autoConnect`), their junctions rounded by `junctionRadiusM`. An end
   where ground meets its floor (or passes the mouth of a shaft) is open and cut off square; an end
   in a room is joined to it. A tunnel that reaches a room is cast with the room's building in one
   piece: an entrance is proposed where it passes through the room's wall, roof or floor slab (none
   where an open entrance already lets half of it through), from the room's floor up where the
   floors meet, and every corner where tunnel and room cross is rounded. Its floors, cut where a
   room's floor or a junction takes over, are gameplay like the rooms'.
9. **Depth** (`extrude`). The cast section is extruded back, drawn higher by the view's rise: the
   rear walls behind the building's inside (its rooms and the passages and hatches between them, so
   an opening between rooms never shows as a hole in it, at `Style::depthM`; its tunnels at their
   own depth), the faces running back that the eye sees from above (each as deep as the room or the
   tunnel it belongs to), the front cross-section (no front wall) and a bevel along its edges.

What a player collides with is exact and does not depend on the casting: `Building::floors`,
`Building::solid`, `Building::tunnelSpace` and the openings' boxes.

## Example

```cpp
#include "prkos/procgen/buildings/extrusion.hpp"

std::vector<prkos::buildings::Room> rooms{
    {u"hall", {.left = 0, .right = 12, .top = -5, .bottom = 0}},
    {u"store", {.left = 12, .right = 18, .top = -3, .bottom = 0}},
    {u"loft", {.left = 0, .right = 6, .top = -9, .bottom = -5}},
};
prkos::buildings::Style style;                                  // 0.5 m walls, 0.4 m partitions
const std::vector<prkos::Path> ground{{u"street", {{-20, 0}, {-1, 0}}}};
auto built = prkos::buildings::generate(rooms, style, {}, ground); // one building of three rooms,
                                                               // a passage, an entrance from the street
auto mesh = prkos::buildings::extrude(built, style, prkos::Perspective{});
for (const auto& v : mesh.vertices) {                          // three per triangle, back to front
    auto rgb = prkos::buildings::neutralColour(v, {-.39f, -.84f, .37f});
}
```
