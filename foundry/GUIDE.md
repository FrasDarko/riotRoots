# Foundry: user guide

Foundry is the level editor of Seed & Sprocket. You sketch the level roughly: you draw the lines the player
walks on and place buildings. The engine generates the rest: rock, decks, supports, rooms and their
materials. Everything you do is one undoable step, and a level file stores only your decisions. The
generated parts are rebuilt every time the level is opened.

```sh
build/release/bin/foundry                                         # an empty level
build/release/bin/foundry --open assets/levels/examples/rock-gallery.json
```

To see what Foundry can do, open **File → Examples → Foundry showcase**: a 260 m terrain in four
levels (a valley, two plateaus and a ridge, joined by ramps) with seventeen rooms in all five
palettes. It has rooms joined and stacked, a cellar under the plateau's cap and two rooms dug into
the ground with tunnels, rooms raised on props and on a pedestal, a bridge between two towers, a
deck leaving a cliff, a framed workshop, and every room shape and frame style.

## A level in five minutes

1. **File → Examples → Rock gallery** opens a finished terrain. Alternatively, start empty and press **T**.
2. With the **Terrain** tool, **Shift+drag** from left to right to draw a level of rock. Press **D** (or
   click **Draw**) so that a plain drag draws.
3. Drag the round points to shape the line. A flat preview of the rock follows the pointer. The
   painted rock appears when you release.
4. In the inspector's **Terrain** tab, move the sliders: number of arches, hole density, cap thickness
   and so on. **New seed** rolls a different rock for the same lines.
5. Add structures with **Surface** (decks), **Mount** (bearings) and **Building** (rooms). Decks stand
   on the rock below them by themselves; a **Mount** is only needed where you want a column of your
   own. Rooms that touch are cast as one building (below).
6. Press **Ctrl+S** to save. On the first save Foundry asks for a path.

## The screen

| Part | What it shows |
| --- | --- |
| Toolbar | file menu, undo and redo, the tools, zoom (**-**, **+**, **1:1**, **Fit**) and the inspector toggle |
| Hint line | how the current tool is used, under the toolbar |
| Canvas | the level as the game draws it, plus the guides of the current tool |
| Minimap | the whole level in the lower-right corner: rock, structures, lines and the visible area (white). Click or drag in it to move there. |
| Inspector | **Selection**, **Terrain**, **Buildings**, **Display** and **Survey** tabs on the right |
| Status line | saved or modified, the scale in pixels per metre and the last message |

Hover over any button or field to see what it does. When a control is greyed out, its tooltip
explains what it needs.

## Camera

These controls work the same in every tool. They follow the terrain prototype's editor.

| Do | To |
| --- | --- |
| drag empty space (Select and Terrain tools), right or middle drag, Space+drag | pan |
| mouse wheel | zoom around the pointer |
| horizontal scroll, arrow keys | pan |
| **+** / **-** | zoom around the centre |
| **F** or **Home**, **Fit** | fit the whole level |
| **1:1** | one screen pixel per terrain unit (24 px per metre): the rock at its painted resolution |
| click or drag in the minimap | centre the view there |

You can zoom out until the level is half the canvas size, and pan until it nearly leaves the
canvas. Foundry stops you there, so the level is never lost.

## Tools

| Tool | Key | Use |
| --- | --- | --- |
| Select | V | click an element to inspect it, drag it to move it. Drag a deck vertex or a room edge to reshape it. **Alt+click** inserts a vertex; a double click on a tunnel or a platform inserts a point. **Ctrl+click** groups elements. |
| Terrain | T | draw and shape the rock (below) |
| Surface | P | drag once for a straight deck, or click its vertices one by one. **Enter** finishes, **Esc** cancels. |
| Mount | A | click below a deck to place a bearing that can carry it |
| Reserve | R | drag a rectangle that construction must keep free |
| Building | B | four modes; **B** again goes on to the next. **Room**: drag a rectangle to draw a room; drag a room to move it, its edges and corners to resize it; double-click a wall, deck or roof to open it. **Opening**: click a wall, deck or roof to open it; before the click, the opening it would add is outlined in green with what it does, and the buildings are shown as it would leave them. **Tunnel**: click the points of a tunnel (below). **Platform**: click the points of a platform's top (below). |

### Buildings

A building is drawn as plain rectangles, one per room. The rectangle is the room's space: its lower
edge is the floor characters walk on, at exactly that height. Rooms that share part of an edge are one
building, cast in one piece, like cells of a honeycomb: one outer contour, every room hollowed out
of it. The joined rectangles decide the contour's shape; each room gives its own stretch of it its
character. A small room is cast almost as a capsule, a wide hall gets a broad, calm roof and wide
rounded ends, a tall room softly bulging walls and a domed top, and a narrow connector stays narrow.
Where one room passes on to the next, walls and roofs draw in to a shallow waist, even where their
roofs run on in one line. Straight walls keep their thickness; round the corners and where rooms join
the structure thickens gradually. Two rooms side by side share one partition,
two stacked rooms one deck (the upper room's floor and the lower one's ceiling), both thinner than the
outer walls and rounded where they meet them; rooms drawn over each other are one open space. Rooms
that do not touch, or touch only at a corner, are separate buildings. Gaps between rooms stay open: an
H stays an H.

Buildings get their openings by themselves, as proposals. Where two rooms side by side have the height
for one, a **passage** is cut through their partition from the higher floor up, with a rounded lintel;
one that would leave less than half a metre of partition above it takes all the height. Where ground
outside (a terrain line, a path or another building's roof) meets a room's floor beside an outer wall,
an **entrance** is cut through that wall; rooms joined by passages that have no such ground get one
where ground lies at most 1.2 m below a floor, and none where nothing is near. **Hatches** through the
decks are proposed only when asked for. There are no stairs, ladders or doors: an opening is a gap in
the mass. Behind a passage or a hatch the rear wall runs on; an entrance opens to what lies behind the
building.

With the **Building** tool, drag across empty space to draw a room. Drag a room to move it, an edge or
corner to resize it; the **Select** tool does the same. Corners snap to the room grid (Display) and to
the edges of the rooms and the floors nearby; **Snap** on the toolbar turns that off, and **Alt** places
freely while it is held. **Delete** removes the selected room.

While the Building tool is active or guides are shown (**G**), openings are outlined: proposals in
blue, openings you changed or added in orange, closed ones grey and crossed. Click one to choose it,
drag it along its wall or deck to move it, an end to make it longer or shorter; ends land on a tenth
of a metre unless Snap is off or Alt is held. **Delete** closes a proposed opening, which stays in the
level shut, and removes one you added. Double-click a partition, a deck, an outer wall or a roof to
open it there, or to open a closed opening again; roofs are opened only by hand.

The **Buildings** tab lists the rooms, edits the selected room or the chosen opening in metres (an
opening can be closed, opened, put back as proposed, or removed if you added it) and sets how every
building is cast: the thickness of outer walls, floors and roofs and of partitions and decks, how
round corners are inside and out, how far sides
swell, how much each room shows as a cell of its own (**Cell definition**), how deep the waists where
rooms meet are (**Joint pinch**), how unlike one room's sides are (**Asymmetry**), how much the
structure thickens round corners and where rooms join (**Corner thickening**), how deep the
buildings reach back, and a seed that varies the swelling. **Rounded edges (profile E)**, on by
default, rounds the front's edges back into the depth by the local thickness, with a cove where the
rear wall meets a floor or a ceiling (**Rear cove**), a jamb in the back of each side opening
(**Jamb depth**) and a soft edge round windows (**Window edge**); off, the faces are flat with a
**Bevel** along the front. **Rib width** sets the width of the platforms' supports. **Openings**
turns automatic passages, hatches and entrances on and off and sets the passages' height, the width of
hatches and roof openings and how far their edges are rounded. Each slider is one undo step. **Material** sets what all the level's buildings are cast from, a matt ceramic
with patches of four colours in its mass: the **Palette** (five of them), the **Pattern seed** (where the
patches lie), the **Patch size**, how far the other colours stand off the main one (**Pattern strength**; 0 is
one colour), the **Relief** the light sees, and the **Wear**. The pattern lies in space, so it runs over every
corner and joint and stays where it is while you lengthen a platform or move a wall; it changes only how
buildings look, and nothing is cast again. Buildings are drawn in the level's view: the front shows the cut through the mass,
every room shows its rear wall, and the tops of roofs and floors run back.

A room's **Windows** (in its section of the tab) go through its rear wall: **Add window** opens one in
its upper middle, and its sides and corner radius are set in metres. A window shows only where the rear
wall is, and moves with its room.

#### Buildings in the rock

A building drawn into the terrain is set into it. The rock its mass covers, and the free space of its
openings, are taken out: from the picture, at the depth the building really reaches, and from what
characters meet there. The rock itself is never changed: it is worked out again from the terrain and
the buildings as they are, so it does not matter which was drawn first, and a room moved, deleted or
taken back by undo gives the rock back as it was, caves included. Changing the terrain under a
building moves the cut, the contact and the supports with it. Where the rock meets the front of the
mass it closes over its edge in a thin seam, **Rock contact** in the casting settings (0.22 m; a slab
gets a quarter of its thickness at most, and a seam never reaches into a room or a passage), so the
building reads as set into the rock, not pasted onto it. The seam is only where the rock lies against
the edge: a slab laid level with the top of a cliff shows none of the cliff's surface along its top. Where the rock lies deep behind the front,
the seam fades out.

A room's or a platform's **Terrain masking**, on by default (and a tunnel's, in its inspector), sets
it into the rock; off, the rock stays whole over it and covers it where it lies in front, and no
passable space appears there. A platform takes the rock its slab covers and, at an end that lies in the
rock, what stands on it there lower than 2 m, so that a bridge lies open on a ledge a little higher than
it; it digs no passage into a cliff. Supports take none. An
entrance that leads into solid rock is outlined in red: the rock outside is not dug away for it, so
close it, move it or reach it with a tunnel. A tunnel whose end comes out of the rock into a cave or
the open air gets an opening there; an end in solid rock stays closed. The **Walkable** lines of the
Terrain tab show what characters walk on: the rock's tops outside what the buildings take, the
buildings' floors and the drawn paths.

Where rock and building meet, the rock keeps traces of it: round the edge it is broken to pieces, smaller
ones nearer the building, and some have fallen out, while other stretches stay almost untouched. Sediment
lies against the rock over roofs and fills the corners, with stones among it, and minerals stain both. They
appear by themselves a moment after the painted rock, follow the buildings and leave nothing behind when
one moves. They are only for the eye: what characters walk on and what carries a platform stay exactly as
they were, so the rock never breaks at a walking line, an opening or a support. There is nothing to set
and nothing is saved in the level; `--contacts` (below) hides them or shows how they were found.

#### Tunnels

A tunnel is drawn as a line of points, and one tunnel can be a corridor, a slope and a shaft in turn.
In the Building tool's **Tunnel** mode, click to set the start, then click each point after it. The
buildings follow the pointer as they would be cast: the tunnel's space, its walls, its rounded bends
and the openings it would get. Double-click to place the last point and finish, or press **Enter** to
finish at the last point placed. **Backspace** takes the last point back, **Esc** drops the path.
**Shift** keeps the segment at a whole multiple of 15 degrees; **Alt** places freely while it is held.
By the pointer the canvas shows the length and slope of the segment being drawn.

The line is the tunnel's **floor** by default (**Floor line** on the toolbar): characters walk exactly
on it, and the space lies above it whichever way the line runs. With **Centerline** the line runs
through the middle of the space, and a wider tunnel widens to both sides. A segment steeper than 70
degrees is a shaft, whose line is always its axis: where a corridor turns into a shaft the floor runs
on to the shaft's axis and stops there, open toward the shaft; after the shaft the line is a floor or a
centre line again. The selected tunnel's line is drawn in orange: a floor solid with ticks toward the
space, a centre line dashed, a shaft's axis dash-dotted. The clear width is measured square to the
line, without the walls.

Points snap, in this order, to the ends of tunnels, the foot of an opening, the line of a tunnel, the
floors of rooms and the room grid; the target is marked and named before you click. A tunnel that ends
in a room enters it through an opening it already has, or gets one where it passes through the wall,
the roof or the floor slab, with no threshold where the floors meet. A click on a tunnel starts a
**branch** with that tunnel's settings. Tunnels that cross join their spaces, and the walls inside the
junction go, when both have **Auto connect** on; with it off each keeps its walls. The entrances a
tunnel gets follow it when it moves and go when it is deleted; the openings you placed stay.

The **Select** tool (or the Tunnel mode, for the selected tunnel's handles) edits a tunnel: drag a
point to move it, a segment to move both its ends, a width handle (the diamond above each point) to
widen or narrow the tunnel there; widths change evenly between points, and a floor stays where it is.
A double click on its line inserts a point. **Delete** removes the chosen point, or the tunnel when it
is selected as a whole. The inspector sets the tunnel's line, clear width, wall thickness, depth, how
round its bends and junctions are, **Auto connect**, **Terrain masking** (see Buildings in the rock)
and **Inherit building settings** (the
buildings' wall thickness and depth); for the chosen point its position and its own width. Every
change is one undo step.

#### Platforms

A platform is drawn as the top of a slab, where characters walk: out of a wall or a cliff it is a
cantilever, between two a bridge, between two heights a ramp. In the Building tool's **Platform** mode,
click its points one by one, as for a tunnel: double-click or **Enter** finishes, **Backspace** takes
a point back, **Esc** drops it, **Shift** keeps 15 degree steps and **Alt** places freely. A platform
runs one way across, and no segment is steeper than 70 degrees: a point the pointer would put further
stays at the steepest it may. Every point stays where it is placed, the ends too.

Points snap, in this order, to the ends of platforms, the floor at the end of a tunnel (its mouth, with
no threshold), the top of a platform, the floors of rooms, the walking lines of the terrain and paths,
and the room grid; the target is marked and named before you click. While you draw or drag, the slab
is shown as it would be cast with its supports in outline; on release they are placed in depth. A slab
that reaches a room, a tunnel or another platform, or lies on one, is cast with it in one piece: it
blends into the wall under the slab and above it, where the wall rises from its top in a cove, the tops
of two platforms that cross blend lightly, and touching a closed wall opens no entrance. Characters walk
on the drawn line all the same.

With **Auto supports** (the default) the slab gets what it needs: nothing where it lies on the ground
or between two bearings closer than 12 m; a bridge between two; a cantilever from one, anchored in the
rock face or the wall under it (under a short wall its lower rib reaches down to the roof below, and its
ribs are seated in the wall, blending into it in the plane and in depth, never into a room or an opening;
a building less deep than the slab holds none, the support passing behind it); branching columns
from what lies below where nothing holds it: many short ones where the slab runs close over a roof or
another platform, few tall ones high over the ground, each straight under a column that stands on the
slab where it can. A building drawn in the air gets such columns under it too. On the ground a column's
foot spreads under the surface;
on another platform, a deck or a roof it widens into that top and keeps clear of a free end, moving in
from the end by itself when the lower platform is drawn shorter. Supports stand only on what is left:
on rock no building takes, never on their own slab, and never through a room's free space. Where
nothing can carry it, the slab stays and the place is marked with a red cross, **no support**.
**No supports** keeps the slab and its joints alone.

The **Select** tool (or the Platform mode, for the selected platform's points) edits a platform: drag
a point to move it (its supports follow), a segment to move both its ends; a double click on its top
inserts a point, **Delete** removes the chosen point, or the platform when it is selected as a whole.
The inspector sets its thickness (the same however far it spans), how round a free end is below, how
far it blends into what it joins, below and above (**Joint radius**), its supports and, with **Inherit
building settings** off, its own depth and rib width; for the chosen point its position. Every change,
the supports with it, is one undo step.

The rooms of earlier levels (regions and tunnels) are still drawn. Their tools are hidden while the
building module replaces them; `--legacy-rooms` shows them again (the **Region** tool, **Shift+B**,
their inspectors and the **Skins** tab).

### Terrain

The rock is generated from **lines**. Each line is a level of terrain that the player walks on. A
line always runs from left to right. The generator builds rock that carries the line: a cap, a body
with arches and holes, and talus below. A wall higher than 12.5 m steps back in tiers with walkable
benches, and two such walls facing each other make a canyon. The ground line fills everything beneath
it.

| Do | To |
| --- | --- |
| drag a point | move it. A quick preview follows, and the final rock is generated on release. |
| **Shift+drag**, or drag in Draw mode (**D**) | draw a new line from left to right. The trail is simplified to a few points. |
| click a line | select it (it becomes thicker) |
| double-click empty space | add a point to the selected line |
| double-click or right-click a point | delete it. A line left with one point disappears. |
| **Delete** | delete the selected line |

- A **green circle** marks a line end that joins another line. The generator builds a ramp there,
  between the two levels.
- The **green lines** are where a character can actually walk: the rock's tops as the generator
  found them, less what buildings set into the rock take, with the buildings' floors and the drawn
  paths. Turn them off with **Walkable** in the Terrain tab.
- The **dashed line** is the ground line: everything below it is solid. The terrain has no size of
  its own. It reaches a few metres beyond its lines and under everything else the level holds,
  growing in 10 m steps. A line may rise at most 120 m above the ground line. Moving the terrain's
  edge by such a step generates a different rock, because the rock's grain lies in that frame.
  Foundry refuses an edit that would make the terrain wider than 600 m or taller than 150 m.

The **Terrain** tab of the inspector holds the rest:

- the list of lines;
- **Selected line**: the arches, arch width, legs, coves and holes of the rock under the selected
  line (holes 0: a solid block), and how deep the benches of its tall walls are. A wall higher than
  12.5 m is a staircase of cliffs with walkable benches between them; tiers 0 keeps it one cliff.
  For a line that is the floor of a cave, under another line: the height of its passage, how far
  its ceiling hangs down, how open its back wall is (0: no openings) and **Closed cave**: at 1 the
  openings show dark rock behind the back wall instead of the sky, and the cave gets only the light
  its mouths and shafts let in, darker the further in; lamps light it. 0 leaves an open gallery.
  A slider marked *(terrain)* shows the terrain's value. Moving it gives the line its own value,
  and **Terrain's values** takes it back. A line with its own arch, leg or cove value gets new coves,
  arches and legs of its own. Those of the other lines stay exactly as they were;
- the **seed**: the same seed always gives the same rock;
- the **shape** sliders, with **Default shape** to reset them;
- the **rock look** (below);
- the **ground line**, in metres;
- **Add terrain** and **Remove terrain**.

While a slider moves, the canvas shows a preview. Releasing it generates the rock in the background
and records one undo step.

**Rock look** chooses how the rock is built and painted. **Legacy** is the look of levels from before
OchreV1, and such a level keeps it until you switch. **OchreV1**, the look of new terrains, starts with
every parameter at its default. Switching back to Legacy drops its parameters and colours (undo brings
them back). OchreV1 needs the Voronoi rib style and holes that are gaps between ribs, as a terrain has by
default; the section says so when the shape sliders are set otherwise. It holds:

- thirteen sliders, each with a **Reset** to its default. Those from *Compactness* to *Outline warp* change
  the openings of the whole terrain, so all of its rock is generated again. The others, from *Tone patches*
  to *Fine detail*, only paint the rock;
- the **Palette**: ochre, slate, terracotta or olive;
- a swatch for each of the seven colours of the palette. Click it to choose a colour of your own, which
  stays when the palette changes; **Reset** takes the palette's colour back;
- **View**, which paints one of the numbers behind the look on the canvas instead of the rock, and says
  what its colours mean: compactness, zones, openings, depth, pigment, exposure, erosion, the traces of
  buildings (contact), the peeled rock with its distance and height, the normals or the albedo. It is a
  setting of the editor: it is not saved with the level and undo does not change it.

*Peeled rock* sets how often the outer layer of the rock has broken away: 0 leaves it whole, the default bares
about 4 to 5 % of it, near the edges of plates, cracks, openings and layers.

These sliders show no preview, as none of them changes the outline of the rock: the painted rock follows
when you let go.

Rock generation runs on a background thread, and so does painting, tile by tile. The editor never
waits for either. Until the new tiles are painted, the previous picture stays on screen.

### Room shape

This section and the ones down to **Skins** describe the earlier rooms (regions and tunnels), whose
tools `--legacy-rooms` shows.

A room's rectangle is the space kept clear for movement; its walls, roof and floor stand around it
and never enter it. Select a room to shape it in the **ROOM GEOMETRY** section of the inspector and
with the points on the canvas.

- **Preset** starts from a shape: Automatic (chosen by the room's purpose and varied by the level
  seed), Rectangular, Trapezoid, Asymmetric, Curved roof, Slanted walls, Irregular polygon, Mixed or
  Custom.
- The sliders set the wall lean and bow, the roof's height, curvature and asymmetry, the corner
  radius, and a walking line for the floor (flat at zero). While a slider moves, the canvas shows
  the new outline in light blue; releasing it rebuilds the room as one undo step. Moving a slider of
  an automatic room makes the shape the room's own.
- The **control points** on the canvas are the same shape: squares turn a corner, diamonds curve
  the outline. Drag one to reshape the room; it rebuilds when you let go. Once a point has moved,
  the points replace the wall and roof sliders; **Use values instead** goes back to them.
- **Restore automatic shape** hands the shape back to the room's purpose.

Rooms beside, above or on a deck, and the rock over a room dug into it, limit how far a shape
reaches: a shared wall stays upright where the two rooms share it, and a room under thin rock is dug
for less of its shape. A room keeps the rest of its shape beside a neighbour, and a room that cannot
be built (nothing carries it, or it overlaps another) changes nothing about the rooms around it.

### Rooms that meet

Rooms that touch grow together: where a lower roof meets a taller room's wall, or a roof runs on past
the room standing on it, the corner fills with a rounded cove; a higher floor beside a taller room
gets a bracket into its wall. A room raised above the ground stands on props down to the roof of a
room under it, or to a bed or route; where no prop reaches, a side rests on the wall of a room
beside it. A bridge drawn between two towers therefore stands, and one with a tower on one side
only does not. Draw rooms so that they touch to join them. A room drawn over part of
another is fitted beside it when you let go, so that the two share a wall; one drawn wholly inside
another, or around it, nests in it as drawn.

A **Framed infill** region drawn over part of a room, or inside it, does not take the room's space:
it is not built, and the status line says why. Only a framed region that encloses a whole room owns
its space.

### Frame and wall infill

Below ROOM GEOMETRY, two more sections set what stands in front of the room's back wall. Neither
changes what the player collides with or the space kept clear.

- **STRUCTURAL FRAME**: the **support style** (Automatic, None, Post, Arched or Braced), the
  **frame thickness**, the **rib spacing**, the **rib curvature** (how far a rib curves into the
  floor and the ceiling) and the **terrain embedding** (how far the ribs run into the ceiling, and
  how far the rock where the room meets the terrain laps over its shell). Thickness and spacing read Automatic at the left end of their slider: the room's size
  chooses them. Ribs keep clear of windows and vary a little from one to the next, by the level seed.
- **WALL INFILL**: the **wall coverage** (below 1, recessed bays open between the wall panels), the
  **panel spacing**, the **window density** (Automatic at the left end; 0 means no windows) and the
  **opening distribution** (from one centred window to windows spread along the wall).

### Tunnels

The tunnels between rooms, and from a room to the open, are dug by the engine. Click inside one to
select it; it is outlined in yellow and can be found in **Find owner**. A tunnel never moves, but
its shape is yours:

- **TUNNEL GEOMETRY**: the **floor profile** (Curved, Straight or Segmented: how the floor eases
  where its slope changes; it never steps), the **ceiling profile** (Follow floor, Level, Arched or
  Segmented), the **minimum clearance** over the
  walking line, the **ceiling rise** of an arched or level ceiling, the **entrance** and **exit
  flare** (how much higher the ceiling stands at the left and right mouth), the **transition length**
  over which a flare eases in, and **Auto junction**, which meets each room with one shared portal
  rib instead of two frames.
- **STRUCTURAL FRAME** and **WALL INFILL** work as in a room. A tunnel's ribs are arched unless you
  choose otherwise.
- **Restore automatic tunnel** clears its settings.

When a shape would run the tunnel into a room or up through the ground, the tunnel is dug plain and
the inspector says so; its settings are kept for when they fit.

Every slider in these sections changes the level while it moves; one drag is one undo step.

### Skins

The **Skins** tab chooses how rooms are finished: for the whole level (**Document default**), for a
building, a room or one of its elements. Besides Foundry steel and smoked nickel there are five
painted palettes, **Seed & Sprocket A** to **E** (colourful, bright, warm, blue and exotic industry):
enamelled walls with stains of older paint, cast arches and roofs, metal panel, ceramic or plaster
rear walls above an enamelled, tiled or panelled wainscot, tiled floors, brass, copper and gunmetal
frames, and bolted joint plates in contrasting colours. Each palette has four schemes:
every room takes one of them by its name, so neighbouring rooms differ in colour, and a room keeps
its scheme when the level is edited. A palette's textures load in
the background the first time a room shows it; for a moment the room appears in plain steel.
After changing a skin's JSON or its pictures, **Reload skin assets** reads them again.

### View

The **View** section at the top of the **Display** tab sets how the whole level is seen, rock and
rooms alike, and is saved with the level:

- **Seen from above**: the view angle. Steeper shows more of every upper face: the walkable tops of
  the rock and the floors and roofs of rooms.
- **Sun from the vertical**: where the sunlight comes from, positive from the left.
- **Default view** sets 10 degrees and a sun 25 degrees from the left.

Rooms follow a slider at once; the rock is built for the new view when it is released, as one undo
step. Characters walk the same distance behind the front of rock and of floors: both show a third
of a metre of their upper face in front of a character's feet. One light, the level's sun and ambient
light, lights rock and rooms alike, each answering by its material, and they cast their shadows on each
other, equally deep: a room's roof shades its rear wall, a room shades the rock beside it and the rock
the rooms below it. Buildings set into the rock take part in the sun's shadows in the same way: a roof
or a platform shades what lies below it, inside and out, and the rock around it, and the rock shades
them. Inside a room only the light its openings let in arrives: a room whose rear windows see the sky is
lit as outside, a room without windows (dug into rock, or an attic without them) gets light by its
doorways and tunnels and is dark further in, so that a lamp shows in it; in a dark cave rooms take the
cave's light.

The **Lamp** (K) is a small light that follows the pointer over the canvas in the plane characters move
in, as if one of them carried it, to see how the rock's and the rooms' relief, normal maps and gloss
answer to light. Its sliders set how far it reaches and how strong it is. It lights rooms, castings,
buildings set into the rock and the rock as the sun does, and they cast its shadows: a frame post in
front of a rear wall leaves the wall behind it dark. On the rock it brightens along the stone's own
colours. The sun's shadows are kept and cast again where the level changes or the view moves on, the lamp's
in every frame; the rock and rooms up to about 8 m beyond the canvas on the side of the sun are drawn into
them as well, because their shadows fall into view.

**Weathering** shows the rooms' surfaces cleaner or more worn: **Stains** (colour stains and grime in
joints), **Damage** (chips and scratches through paint and glaze to the primer, cement, brick, wood
or steel under it), **Corrosion** (rust where steel shows) and **Old paint** (older coats of other
colours where the paint has flaked off). At 0.5 each room shows what its skin gives; 0 removes the
layer and 1 covers everything. Captures take `--weathering stains damage corrosion peel`.

**Detail**, at the bottom of the tab, sets how finely the rock is painted and room surfaces are
loaded: **Full** (the default) about as finely as the screen shows them, **Half** at half that
resolution, **Quarter** at a quarter. Coarser detail paints and loads faster and takes less memory;
the picture stays until the new one is ready. The game takes the same choice as `--detail`.

## Keyboard

| Key | Action | Key | Action |
| --- | --- | --- | --- |
| V T P A R B | tools | D | Draw mode of the Terrain tool |
| Ctrl+Z, Ctrl+Shift+Z | undo, redo | Delete | delete the selection |
| Ctrl+S, Shift+F2 | save, save as | Ctrl+O, N | open, new level |
| F, Home | fit the level | + - | zoom |
| W | Why? (show the generator's reasons) | G | structural guides |
| M | material channel | H | texture relief |
| S | level seed | Esc | cancel a gesture or dialog |
| F1 | help | K | lamp at the pointer |

## Files

A level is one JSON file (see `prkosEngine/level/README.md`). The `terrain` block holds the seed, the
area, the ground line, the lines and the shape parameters that differ from their defaults. The game
opens the same file: `build/release/bin/seed-and-sprocket path/to/level.json`.

Levels saved with the retired rock generator open with their walk lines converted to terrain lines.
Saving keeps their original records.

## Command line

| Option | Effect |
| --- | --- |
| `--open level.json` | open a level |
| `--capture image.png` | save the first finished frame and exit (waits for materials and terrain tiles) |
| `--hidden` | do not show the window; use with `--capture` |
| `--focus x y width` | capture a clean canvas centred at (x, y), `width` metres wide |
| `--view clean\|diagnostic\|collision`, `--channel …` | what a capture shows |
| `--contacts off\|on\|joints` | the traces where buildings meet the rock: hidden, shown (the default), or with the joints by kind, how far the rock is broken (amber) and gone (white), and what is kept clear |
| `--trace` | log timings of edits, frames and material uploads |
| `--legacy-rooms` | show the tools of the earlier rooms (Region tool, room and tunnel inspectors, Skins) |
| `--case A..I [--seed 7\|37\|144]`, `--metric` | the generator labs instead of the editor |
| `--version` | print the version and exit |

For example, to capture an image of a level without a window:

```sh
build/release/bin/foundry --open assets/levels/examples/rock-gallery.json --hidden --capture rock.png
```
