# procgen/buildings

Buildings cast in one piece. The designer draws plain rectangles, one per room, and lines of points,
one per tunnel and one per platform; this module turns every group of touching rectangles, with the
tunnels and platforms that reach them, into one monolithic mass with the rooms and passages hollowed
out of it, partitions and decks between them and openings through them, places supports under the
platforms that need them, and draws it all in depth in the level's oblique view.

| Header | Gives you |
| --- | --- |
| `prkos/procgen/buildings/buildings.hpp` | `Room` (with its `Window`s), `Tunnel`, `Platform` and `Opening` (authored), `Style` (how buildings are cast), `Surroundings` (the rock, and the previous cast to reuse), `generate` and its `Building`: the exact footprint, the cast outline, the hollows, the partitions and decks rooms share, the tunnels' space, the openings (`Cut`), the floors, the gameplay solid, its cast section, the supports and the places left `Unsupported` |
| `prkos/procgen/buildings/supports.hpp` | The geometry of supports: `bridgeGraph`, `cantileverGraph` and `treeGraph` (layouts as graphs of ribs), `supportOutline` (the rings a graph casts) and `supportSurface` (its rounded face in depth) |
| `prkos/procgen/buildings/extrusion.hpp` | `extrude`: a building as triangles in draw order (the rear wall with its windows, the supports, faces running back, the front cross-section with its rounded or bevelled edge), and the neutral material's shading |

Internal: `src/casting.hpp` (the control polygon of a cast ring, shared by rooms, tunnels and
platforms), `src/tunnels.hpp` (a tunnel's exact space and structure, and their casting) and
`src/platforms.hpp` (a platform's slab and cast shape, and where its supports go).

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
9. **Platforms** (`Platform`). A line of points is the top of a slab, exactly where characters walk,
   running one way across and no segment steeper than 70°; every drawn point stays where it is. The
   slab hangs `thicknessM` under it, square to each segment, its underside joined in mitres. A slab
   that reaches a room, a tunnel or another slab is cast with it in one piece: its top meets a tunnel
   mouth's floor with no threshold and a room's wall without opening it, and its underside blends into
   what it joins over `jointRadiusM`. The slab joins that structure before either is rounded: where
   the structure's cast is rounded away at a joined end (a slab leaving a rounded corner), the slab's
   cast runs on into it and the notch under the drawn end is filled, so no end face and no second
   rounding show at the joint. A free end keeps its full top and is rounded below by
   `endRoundingM`. Its floor is gameplay like the rooms'.
10. **Supports** (`Building::supports`), placed for platforms on `SupportMode::Auto`, only where a
    slab hangs free (sampled along its underside against the rock and the buildings): a slab lying on
    the ground all along needs none. A free run held at both ends, 12 m or longer, is a bridge
    (`bridgeGraph`); held at one end, a cantilever (`cantileverGraph`), anchored in the exposed rock
    face or wall under that end (ground a slab lands on is no face: a span that lands on it hangs
    from its other end); held nowhere, a column (`treeGraph`) from the first ground straight
    below, its crown reaching the slab under the rooms that stand on it. The face is found as the
    buildings are cast, and ends where it turns into ground (a lower roof), meets an opening or a
    room, or stops. On rock the ribs stay astride it, and the end G only where its cap stays in the
    rock. On a building each rib is followed from the slab until it enters the structure (under a
    short wall the lower rib finds the roof below, aimed up the face where the roof is too thin to
    bury its end) and is seated in the middle of what the structure leaves before a room, never
    narrowed; the ribs along the face stay hidden in it, narrowed to fit, or are left out, G with
    them, and the joints between ribs and face are rounded by `jointRadiusM`. A building holds a
    support only where it reaches as far back as the support does (it passes behind a shallower
    one). No part of a support may reach into a room, a tunnel or an open opening. Where nothing can
    anchor one
    the slab stays and the place is reported (`Building::unsupported`). A support's outline is
    `supportOutline` of its graph, blended into the buildings it is seated in, its depth
    `supportSurface` (profile E, about 0.30 m deep for a
    0.36 m rib, bent towards the viewer where it meets the slab). Its slab and the buildings it is
    seated in hide what lies in them, and round each joint the support is blended into them in depth
    too, as one cast (a local smooth union: k 0.30 m at the slab, 0.40 m at a wall, 0.35 m at a roof,
    never more than the structure is thick there). The surface is skipped in a draft
    (`Surroundings::draft`) and reused from the previous cast while its outline, depth (with the
    structure it is joined to) and rock stay. The placement is `src/supportPlacement.cpp`.
    Supports add no walk surface and no solid.
11. **Depth** (`extrude`). The cast section is extruded back, drawn higher by the view's rise: the
    rear walls behind the building's inside (its rooms and the passages and hatches between them, so
    an opening between rooms never shows as a hole in it, at `Style::depthM`; its tunnels and
    platforms at their own depth), the windows through it with a soft edge (`windowEdgeM`), the
    supports behind the slab, the faces running back that the eye sees from above (each as deep as
    the room, tunnel or platform it belongs to) and the front cross-section (no front wall). With
    `Style::rounded` (profile E, the default) the edge where the section turns back is a quarter of
    a superellipse whose radius follows the local thickness, the rear wall meets floors and ceilings
    in a cove (`rearCoveM`) and a side opening's wall returns as a jamb in the back of the depth
    (`jambM`); without it, the faces are flat with a bevel (`bevelM`). The whole building is one
    material: inside a hollow a surface is lit less the deeper it lies, continuously, so no edge of
    light shows where one kind of surface turns into another, and every vertex gives back where it lies
    before the projection in the building's own frame (`materialPosition`, from `Building::origin`, the
    first room's corner), so that a pattern laid on it runs over the joints and stays put when a
    platform is lengthened.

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

// A balcony out of the store's right wall, over rock that ends at the wall: a cantilever under it.
prkos::buildings::Platform balcony{.id = u"balcony", .points = {{18.25, -2}, {26, -2}}};
prkos::buildings::Surroundings around;
around.rock = [](prkos::WorldPoint p) { return p.x < 18.25 && p.y > .5; };
built = prkos::buildings::generate(rooms, style, {}, ground, {}, std::span{&balcony, 1}, around);
built.front().supports;                                        // one Cantilever, in depth
```
