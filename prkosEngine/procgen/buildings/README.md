# procgen/buildings

Buildings cast in one piece. The designer draws plain rectangles, one per room, and lines of points,
one per tunnel and one per platform; this module turns every group of touching rectangles, with the
tunnels and platforms that reach them, into one monolithic mass with the rooms and passages hollowed
out of it, partitions and decks between them and openings through them, places supports under the
platforms that need them, and draws it all in depth in the level's oblique view.

| Header | Gives you |
| --- | --- |
| `prkos/procgen/buildings/buildings.hpp` | `Room` (with its `Window`s), `Tunnel`, `Platform` and `Opening` (authored), `Style` (how buildings are cast), `Surroundings` (the rock, and the previous cast to reuse), `generate` and its `Building`: the exact footprint, the cast outline, the hollows, the partitions and decks rooms share, the tunnels' space, the openings (`Cut`), the floors, the gameplay solid, its cast section, the supports and the places left `Unsupported`, and what it takes of the rock (`cut`, `taken`) |
| `prkos/procgen/buildings/supports.hpp` | The geometry of supports: `bridgeGraph`, `cantileverGraph` and `treeGraph` (layouts as graphs of ribs), `supportOutline` (the rings a graph casts) and `supportSurface` (its rounded face in depth) |
| `prkos/procgen/buildings/windows.hpp` | `Window` (authored: a rectangle on a rear wall, or over a roof (`Window::roof`), a `WindowKind` and its sizes), `windowOf` (a window with the sizes that suit its kind) and `CastWindow`: the clean frames, the openings and the ribs cast from it |
| `prkos/procgen/buildings/terrainCut.hpp` | `cutField`: the rock the buildings take as a field a renderer samples (the signed distance to the edge of the cut, the contact with the shell left in, and how far back it reaches) |
| `prkos/procgen/buildings/extrusion.hpp` | `extrude`: a building as triangles in draw order (the rear wall with its windows, the supports, faces running back, the front cross-section with its rounded or bevelled edge) and the glass of its roof windows (`Mesh::glass`), where each vertex lies in the material and how much of the light gets there |
| `prkos/procgen/buildings/shell.hpp` | What the surfaces `extrude` draws are made from, for those who need the surfaces and not the triangles: `shellRings` (the rings of the cross-section with how they are rounded and how far back every edge runs) and `RibSurface` (how far the ribs of a window reach at every place, and what their cross-section is there) |
| `prkos/procgen/buildings/material.hpp` | `Material`: what a level's buildings are cast from, a ceramic with pigment of four colours in its mass and a skin of shallow, cracked cells; its `palettes`, `pigmentShares`, which pigment lies at a place, and `reliefAt`, the height and slope of its skin there |

Internal: `src/casting.hpp` (the control polygon of a cast ring, shared by rooms, tunnels and
platforms), `src/tunnels.hpp` (a tunnel's exact space and structure, and their casting),
`src/platforms.hpp` (a platform's slab and cast shape, and where its supports go), `src/windows.hpp`
(casting one window; `src/windowSites.cpp` finds what stands round it, `src/roofWindows.cpp` casts those in
roofs), `src/windowLayout.hpp` (how a
window is divided: cells, branches, spans), `src/faces.hpp` (how the edges of a section are rounded and
where coves run along them, shared by `extrude` and `shellRings`).

A building carries what others hang in it, for the eye only (`Building::fittings`: lamps, from
`prkos/procgen/lightFixtures`): `extrude()` draws it with the building, and nothing else knows it.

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
   meets the floor: the walking lines the caller passes and every building's roofs, at most a step
   of 0.5 m over or under the floor and 1.5 m from the wall; a group of rooms that open into each
   other with none of those gets one where ground lies at most 1.2 m below a floor. No opening
   leaves a piece of structure shorter than half a metre: it runs on to the end instead. All of
   these are proposals: an authored `Opening` at the same place moves, resizes or closes one, and
   one where nothing is proposed adds it, through the roof too. `openingPlaces` lists every place an
   opening can go, for an editor that adds them.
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
   where ground meets its floor (or passes the mouth of a shaft) is open and cut off square, and with
   rock given one that leaves the rock into free space too (step 12); an end in a room is joined to it. A tunnel that reaches a room is cast with the room's building in one
   piece: an entrance is proposed where it passes through the room's wall, roof or floor slab (none
   where an open entrance already lets half of it through), from the room's floor up where the
   floors meet, and every corner where tunnel and room cross is rounded. Where it runs in through
   open entrances it makes one passage with the room: what of the room's walls, and of the corner
   between two such entrances, lies in its space goes, no jamb stands in the back of it, and its own
   structure stays in the entrance (the floor of a slope is carried through the wall). A floor that
   comes down onto the room's floor runs on along it, level, never under it and without an opening
   in the floor slab. Its floors, cut where a room's floor or a junction takes over, are gameplay like
   the rooms'; a room's floor gives way where the tunnel's structure stands on it.
9. **Platforms** (`Platform`). A line of points is the top of a slab, exactly where characters walk,
   running one way across and no segment steeper than 70°; every drawn point stays where it is. The
   slab hangs `thicknessM` under it, square to each segment, its underside joined in mitres. A slab
   that reaches a room, a tunnel or another slab, or lies on one, is cast with it in one piece: its
   top meets a tunnel mouth's floor with no threshold and a room's wall without opening it, and it
   blends into what it joins over `jointRadiusM`, under the slab and above it: a wall rises from its
   top in a cove, and the tops of two slabs that cross blend over half as much (the floors stay the
   drawn lines, a cove rising over their end). Every such curve leaves and meets the faces along
   them, also where a face bends within its reach. The slab joins that structure before either is rounded: where
   the structure's cast is rounded away at a joined end (a slab leaving a rounded corner), the slab's
   cast runs on into it and the notch under the drawn end is filled, so no end face and no second
   rounding show at the joint; where the wall is cast thinner than drawn, the slab ends inside it and
   never shows in the room behind, and an end is drawn on into what it joins only as far as its whole
   section lies in it. A free end keeps its full top and is rounded below by
   `endRoundingM`. Its floor is gameplay like the rooms'.
10. **Supports** (`Building::supports`), placed for platforms on `SupportMode::Auto`, only where a
    slab hangs free (sampled along its underside against the rock and the buildings): a slab lying on
    the ground all along needs none. A free run held at both ends, 12 m or longer, is a bridge
    (`bridgeGraph`); held at one end, a cantilever (`cantileverGraph`), anchored in the exposed rock
    face or wall under that end (ground a slab lands on is no face: a span that lands on it hangs
    from its other end); what no face holds stands on columns (`treeGraph`), each from what lies
    straight below its own axis, its crown reaching the slab under the rooms that stand on it. A crown
    is about one and a half times as wide as its column is tall, so a slab close over a roof stands on
    many short columns and one high over the ground on few tall ones, and no rib runs much flatter than
    40 degrees; of all rows of columns that carry the whole stretch (the slab spans 6 m alone between
    two crowns, 2.5 m at a free end) the one with the least height in all is taken, a column near the
    edge of what it would stand on counting taller. The slabs are taken from the highest down, and
    each puts a column under those that stand on it where it can, so that a load runs straight down
    from slab to slab into a building or the ground; a column keeps clear of every other structure and
    of the supports placed before (0.2 m from their ribs, `supportClearM`), so that none cross, and a
    bridge or a cantilever whose ribs would run through one of them gives way to columns. A column
    taller than 16 m is cast wider. With
    rock given, a building that hangs over the open is carried the same way under its underside
    (`Support::platform` empty): columns 1.8 times as wide, under what stands on its roofs. Where no
    row of columns reaches the whole stretch, one column carries it with a crown as wide as the
    stretch. On the ground the column's foot
    spreads in two ribs along it, each kept only as long as the rock buries its end (shortened by
    half a metre at a time, left out under a metre). On the top of a structure that reaches as far
    back as the column (another slab, a deck, a roof; `Support::standsOn`) it has no such ribs: the
    trunk widens into the top (`SupportFoot`), over its footprint r / |v · n| and a flank either
    side that leaves the trunk along its own direction and lands along the top, `jointRadiusM` long
    where the top has room and as long as it has otherwise, each side by itself. The top is followed
    from the axis as it is cast, up to a corner, a wall or the rounding of a free end; where the
    footprint has no room at the axis, the foot alone moves along the top by the least that fits and
    the trunk leans from it to the first fork, the crown and its contacts staying; where it fits
    nowhere the slab is reported unsupported. The foot's outline closes inside what it stands on (0.4
    of its thickness, 0.2 m at most), never through its underside or its end, and is blended into it
    in depth over the footprint. The face is found as the
    buildings are cast, and ends where it turns into ground (a lower roof), meets an opening or a
    room, or stops. On rock the ribs stay astride it, and the end G only where its cap stays in the
    rock. On a building each rib is followed from the slab until it enters the structure (under a
    short wall the lower rib finds the roof below, aimed up the face where the roof is too thin to
    bury its end) and is seated in the middle of what the structure leaves before a room, never
    narrowed; the ribs along the face stay hidden in it, narrowed to fit, or are left out, G with
    them, and the joints between ribs and face are rounded by `jointRadiusM`. A building holds a
    support only where it reaches as far back as the support does (it passes behind a shallower
    one). No part of a support may reach into a room, a tunnel or an open opening, unless the platform
    asks for it: on `SupportMode::Indoors` a column may stand on a room's floor under the slab. Where
    nothing can anchor one
    the slab stays and the place is reported (`Building::unsupported`). A support's outline is
    `supportOutline` of its graph, blended into the buildings it is seated in, its depth
    `supportSurface` (profile E, about 0.30 m deep for a
    0.36 m rib, bent towards the viewer where it meets the slab). Its slab and the buildings it is
    seated in hide what lies in them, and round each joint the support is blended into them in depth
    too, as one cast (a local smooth union: k 0.30 m at the slab, 0.40 m at a wall, 0.35 m at a roof,
    never more than the structure is thick there). The surface is skipped in a draft
    (`Surroundings::draft`), as is the rounding of a column's joints with what it stands on, which
    only the surface shows, and reused from the previous cast while its outline, depth (with the
    structure it is joined to) and rock stay. The placement is `src/supportPlacement.cpp`.
    Supports add no walk surface and no solid.
11. **Depth** (`extrude`). The cast section is extruded back, drawn higher by the view's rise: the
    rear walls behind the building's inside (its rooms and the passages and hatches between them, so
    an opening between rooms never shows as a hole in it, at `Style::depthM`; its tunnels and
    platforms at their own depth), the windows through it (step 13), the
    supports behind the slab, the faces running back that the eye sees from above (each as deep as
    the room, tunnel or platform it belongs to) and the front cross-section (no front wall). Faces
    and supports are drawn lower first; a sloping face is drawn in pieces that each rise 3 cm at
    most, placed by their lower end, so that a long ramp covers what hangs under its upper part and
    carries what stands on its lower part. A support's surface is drawn as far as it is turned
    towards the eye; the triangles its outline runs through are cut there, at the point where the
    curve of the surface between two of their corners (a parabola leaving each corner in its tangent
    plane) turns away, so the underside of a rib ends in a smooth line and not in the steps of the
    grid the surface was solved on. A caller that draws some buildings behind the rock and
    some in front keeps a column with what it stands on (`drawnInFront`; `extrudeLayers` draws both groups). A face is shaded with its
    own normal up to a corner sharper than 30 degrees and with the curve's where the outline turns
    less, so a flat top is lit evenly from end to end. With
    `Style::rounded` (profile E, the default) the edge where the section turns back is a quarter of
    a superellipse whose radius follows the local thickness (the largest disc that fits into the
    section there, so a slab's length is never taken for its thickness), the rear wall meets floors and ceilings
    in a cove (`rearCoveM`), which runs out over half a metre where a curve leads out of the building,
    and a side opening's wall returns as a jamb in the back of the depth
    (`jambM`), drawn on behind the wall over the opening so that the eye finds no gap between that wall,
    which may be cast further out than drawn, and the rear wall, but not where a tunnel runs in, whose space
    goes on behind it; without it, the faces are flat with a bevel (`bevelM`). The whole building is one
    material: inside a hollow a surface is lit less the deeper it lies, continuously, so no edge of
    light shows where one kind of surface turns into another (along a curve from inside to outside the
    shade fades, `MeshVertex::hollow`), and every vertex gives back where it lies
    before the projection in the level's frame (`materialPosition`), for what that material shows there:

    **The material** (`material.hpp`). All buildings of a level are cast from one ceramic whose pigment,
    in four colours, is a field in space: a smooth noise, displaced by another, gives large patches
    (`Material::patchM`, 2.8 m) with irregular edges a few centimetres wide. Where the field is low lies
    the secondary colour, where it is high the accent, between them the dominant one, and a field of its
    own strews the rare fourth: 55, 25, 15 and 5 % of the mass. It is sampled where the final surface
    lies and by nothing else, not by the wall or floor it belongs to nor by how it is turned, so a patch
    runs from a rear wall over the cove onto the floor, round the front's edge, from a tunnel into a
    room and from a slab into its support, and nothing has to be matched by hand. The frame is the
    level's because it is the one every building shares: a support may stand on another building, and
    buildings grow together. What stays where it is keeps its pattern when a platform is lengthened, a
    wall moved or the order of rock and buildings changed; a whole building that is moved goes through
    the pattern. The noise's lattice is turned against the axes, which walls and floors are square to.
    `pigmentShares` defines the pattern; the renderer draws it per pixel with the same arithmetic, held
    together by a test (`prkosEngine/render/README.md`), with the fine relief, the wear and what settles
    at the rock.

    The skin's relief (`reliefAt`, its numbers in `ReliefField`) is a height over the same space, from
    two networks of borders between Voronoi cells, each displaced by a smooth noise: large cells
    (`Material::cellM`, 0.85 m) lie 3 mm lower inside than along their borders, where a crack 1 mm deep
    runs, and a fine crackle (`crackleM`, 0.13 m) comes up in soft zones that take `crackleCoverage` of
    space (`zoneThreshold` turns that into a threshold by a fixed table, never by what a level shows).
    The distance to a border is exact, so cracks are as wide everywhere, and its gradient comes with it:
    the slope needs one evaluation, with the displacement and the zones in it. Nothing of this is in the
    mesh, the outline or the collision; its patterns have seeds of their own, so its borders do not follow
    the colours'.

12. **Set into the terrain** (`Building::cut`, `cutField`). The terrain itself is
    never changed: T = T0 − (E ∪ O ∪ P) is derived from the terrain and the buildings as they are,
    whenever either changes, so it does not matter which was drawn first, and moving or deleting a
    building gives the rock back, caves and all. E is the whole cast envelope of the rooms and tunnels
    set into it (`terrainMasking`, on by default): walls, roofs, floor slabs and the space inside, as
    far back as each reaches (a room's cast face with its structure where that runs on past the face,
    as the square end of a floor slab under an entrance at a corner); O the open openings through it; P the slabs of its platforms, which take
    the rock they overlap and what stands on their ends lower than 2 m (`detail::landing`): the edge of a
    ledge a little higher than a bridge, with a stump up to a metre wide past the end, so that the end
    lies open on the ledge. They dig no passage into a cliff they run into, nor past their ends. An element that keeps the rock takes
    nothing: its exact place (a room's grown by `maxSwellM` and a wall) stays out of its building's cut,
    it is drawn behind the rock and makes no space in it. `prkos::BuiltGround` (`prkos::level`) takes the
    same cut out of the terrain's collision. `cutField`
    samples the cut for a renderer: the rock is cut back to each part of the envelope less its contact
    (`CutPart::contactM`: `Style::contactM`, 0.22 m, a quarter of a slab's thickness at most), so that it
    covers the shell's rounded outer edge where the two meet: only along the stretches of the edge the
    rock left lies against (`CutPart::covered`: rock past the contact and beside it), so that rock whose
    surface only reaches the edge, as a cliff's top under a slab laid level with it, is cut right up to
    the edge and none of its surface shows on the shell; but never nearer
    than `clearM` (4 cm) to a hollow, a tunnel's space or an open opening, and never beyond the
    envelope. What the buildings take matters to the rest: supports anchor in and stand on the rock
    that is left (a gallery in a hall dug into the rock is no longer carried by the rock dug out of the
    hall; as the hall's inside stays free, the place is reported), and a support's `rockRevision`
    covers what is cut near it, so moving one building recasts only the supports whose rock changed. A
    tunnel's end opens where it leaves the rock into free space (more than 60 % of the space past it
    free, the rock lying round its last metres) and stays blind where it ends in the rock, with ground
    there or not. An entrance that would lead into the rock is not proposed; an authored one there
    stays, `Cut::blocked`, so the designer sees it.

13. **Windows** (`Building::windows`), cast last, into the rear walls of rooms and tunnels. The designer's
    rectangle says where windows are wanted and is never changed; the finished building decides what
    becomes of it.

    *Where.* On a grid over the rectangle the free part of the wall is found by distance: less a strip
    along floors, side walls, ceilings, decks and platforms (wider by the cove, and by what the fronts of
    ceilings and decks hide in the level's oblique view), less 0.3 m round a support that comes as far back as
    the wall, less the frames of the windows before it, and, for a window that goes through, less what
    has no free space behind it: rock, or a deeper tunnel. A support that stands in front of the wall
    takes nothing but makes a place less wanted, so openings move out from behind it where they can.
    Every field is taken from the finished supports and walls, so the order of drawing does not matter.
    A window never digs and never moves a wall; where nothing is free nothing is cast.

    *How it is divided.* A `Mosaic` fills the outline with cells of three size classes: seeds are spread
    with the seed's own random numbers, weighted, and settled as a power diagram; one smooth warp bends all
    borders together, so neighbours keep fitting like the pieces of a puzzle and no cell is a copy of
    another. Each cell then gets an opening of its own by metric distances: half the gap off the border,
    a frame, rounded corners. A cell too small for an opening is taken out and the rest settle again.
    A `Clerestory` is the same in one row along the top of what is free, and a `Vent` group two to five
    small recesses, in the arrangement out of six that keeps most. The panoramas are one opening with one
    frame and ribs: `Honeycomb` the borders of four to seven large cells, `BranchNetwork` a main rib
    across with branches that leave it at a slant, `LongSpan` a thin fork at either end and a free middle.
    An arrangement that would leave a splinter of an opening is tried again, then with fewer branches.

    *In depth.* The edge of an opening curves back into the wall over a quarter circle and the wall's
    thickness shows below it as a sill. Ribs are oval in section, lie in the middle of the wall and widen
    into the frame; frame edge, ribs and forks are one surface found on one grid from the distance to the
    openings, with its normal from the same function, so there are no seams, loose ends or doubled
    profiles. Frames and ribs are the building's ceramic without its pigment pattern and wear
    (`MeshVertex::clean`), with a shallow groove round each frame that only bends the light.

    A window in a rear wall is open, or has glass halfway through the wall (`Window::glazed`).

    Windows are for the eye: no floor, no collision. A cast window carries a `key` of what it was derived
    from, its own values and whatever of the building and the rock is near enough to matter, so a change
    elsewhere takes it over from the previous cast (`Surroundings::previous`).

    *Roof windows* (`Window::roof`, rooms only) are the same windows in another wall: every kind but the
    vent, cast by the same steps, with the same frames and ribs. That wall is the roof laid out flat as a
    band about 1.7 m high: its front, over that its top as the default view shows it running back, and over
    that its back, as high as the front. So a window lies halfway back and reaches as far over the one edge
    of the roof as over the other. Of the rectangle only the left and the right count. The roof is free
    where the roof's two faces are those of a plain roof slab (not in its corners), with nothing on it (a
    support, a deck, another room, rock) and the sky free just over it; 0.2 m at the ends of such a stretch
    stay roof. In so low a band a honeycomb is one row of cells about 2 m long, and the forks of branches
    and long spans stand one after another, every other upside down (`detail::bandLines`), their sizes by
    the height of the band. `extrude` then takes the roof's own front, edge and top out of the picture there
    and lays them anew with the windows in them: each place keeps where it shows and gets the depth and the
    turn of the roof. Every opening has a pane of glass, and behind it shows the top of the room's rear
    wall, run on up through the roof, and over that the sky through the part of the window that lies on the
    back. `Building::section` keeps the roof whole: it is as solid as any other, and characters walk on the
    glass. The light goes through the openings, and frames and ribs cast shadows into the room
    (`MeshVertex::thin`).

What a player collides with is what is drawn: the cast `Building::section`, with its rounded roofs, coves,
haunches and joints, in the rock less `Building::cut` (`prkos::BuiltGround`). The shapes before casting
(`Building::solid`, `Building::tunnelSpace`, the openings' boxes) are what the generator lays out with, and
`Building::floors` are the lines floors were drawn at: level between the coves, which rise over their ends.
Supports and windows add nothing.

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
const prkos::buildings::Material material;                      // cream and sage
for (const auto& v : mesh.vertices) {                          // three per triangle, back to front
    const auto p = prkos::buildings::materialPosition(mesh, v);
    const auto shares = prkos::buildings::pigmentShares(material, p); // of its palette's four colours
}

// A mosaic over the hall's rear wall: the openings it has room for, each in a clean frame.
rooms[0].windows.push_back(prkos::buildings::windowOf(prkos::buildings::WindowKind::Mosaic, {1, 11, -4, -1}));
built = prkos::buildings::generate(rooms, style, {}, ground);
built.front().windows.front().frames;

// A balcony out of the store's right wall, over rock that ends at the wall: a cantilever under it.
prkos::buildings::Platform balcony{.id = u"balcony", .points = {{18.25, -2}, {26, -2}}};
prkos::buildings::Surroundings around;
around.rock = [](prkos::WorldPoint p) { return p.x < 18.25 && p.y > .5; };
built = prkos::buildings::generate(rooms, style, {}, ground, {}, std::span{&balcony, 1}, around);
built.front().supports;                                        // one Cantilever, in depth
```
