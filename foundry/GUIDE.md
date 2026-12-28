# Foundry: user guide

Foundry is the level editor of Seed & Sprocket. You sketch the level roughly: you draw the lines the player
walks on and place buildings. The engine generates the rest: rock, the mass of the buildings, their
openings, supports and materials. Everything you do is one undoable step, and a level file stores only your decisions. The
generated parts are rebuilt every time the level is opened.

```sh
build/release/bin/foundry                                         # an empty level
build/release/bin/foundry --open assets/levels/examples/rock-gallery.json
```

To see what Foundry can do, open **File → Examples → Buildings in the rock**: rooms, tunnels and a
platform cast in one piece and set into a terrain.

## A level in five minutes

1. **File → Examples → Rock gallery** opens a finished terrain. Alternatively, start empty and press **T**.
2. With the **Terrain** tool, **Shift+drag** from left to right to draw a level of rock. Press **D** (or
   click **Draw**) so that a plain drag draws.
3. Drag the round points to shape the line. A flat preview of the rock follows the pointer. The
   painted rock appears when you release.
4. In the inspector's **Terrain** tab, move the sliders: number of arches, hole density, cap thickness
   and so on. **New seed** rolls a different rock for the same lines.
5. Press **B** and drag a rectangle to draw a room. Rooms that touch are cast as one building, and a
   building drawn into the rock is set into it. **B** again goes on to openings, tunnels, platforms and lamps
   (below).
6. Press **Ctrl+S** to save. On the first save Foundry asks for a path.

## The screen

| Part | What it shows |
| --- | --- |
| Toolbar | file and tools menus, undo and redo, the tools, zoom (**-**, **+**, **1:1**, **Fit**) and the inspector toggle |
| Hint line | how the current tool is used, under the toolbar |
| Canvas | the level as the game draws it, plus the guides of the current tool and the [rulers](#rulers-and-grid) along both axes |
| Minimap | the whole level in the lower-right corner: rock, buildings, lines and the visible area (white). Click or drag in it to move there. |
| Inspector | **Selection**, **Terrain**, **Buildings** and **Display** tabs on the right |
| Status line | saved or modified, the scale in pixels per metre, where the pointer is and the last message |

Hover over any button or field to see what it does. When a control is greyed out, its tooltip
explains what it needs.

## Vegetation

Click **Vegetation** in the top bar or press **P** to preview planting. Each editor window starts
with this switch off, even for a planted level. Toggling it leaves the document and undo history
untouched. The preview follows walkable rock after building cuts. Rooms and floors stay bare.

Open the arrow next to **Vegetation** for additional controls.

- **Animate wind** runs only in the preview. Leave it off for a still picture that can be cached.
- **Show in game** enables planting in Seed & Sprocket after you click **Apply** and save the level.
  This is independent of the preview switch.
- Select **Grass**, **Flowers** and **Moss** separately. **Density** controls coverage, **Moisture**
  affects the moss, **Wind** controls direction and strength and **Seed** varies the distribution.
- **Planting** offers Poppy, Iris, Tulip, Daisy, Rose or **Nursery mix** for all five. Selecting a
  preset enables **Flowers**. **Original flowers** restores the bundled flower and Aster.
- For a custom planting, enter a filename in **Library**. Save the [Nursery](../nursery/README.md)
  assembly as `.assembly.json` beside the level or in `assets/vegetation`. A file beside the level
  takes precedence. Keep it with the level when sharing. Reapply the settings to reload edits.
  Existing `.library.json` exports still use projected models.
- A `.garden.json` file combines up to 16 different assembly filenames in its own directory.
  See the [five-species mix](../assets/vegetation/nursery.garden.json) for the format.
- **Clear area...** applies pending settings and starts a rectangle. Drag over the rock to remove
  plants inside it. Escape or right-click cancels the gesture. Use **Remove last** and **Apply** to
  restore the last cleared area. Undo and redo work with both settings and rectangles.

Open [Nursery](../assets/levels/examples/nursery.json) and press **P** to see a planted example.
Zoom in to see individual 3D surfaces on a GPU. At a distance the same roots use 2D projections,
then a strip of average colour and coverage. The software preview uses simplified projections.
Use `--vegetation` to opt in when launching Foundry or making a capture.

```sh
build/release/bin/foundry --open assets/levels/examples/rock-gallery.json --vegetation
```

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
| Select | V | click an element to inspect it, drag it to move it. Drag a room edge to resize it; a double click on a tunnel or a platform inserts a point. **Ctrl+click** groups elements. |
| Terrain | T | draw and shape the rock (below) |
| Building | B | five modes; **B** again goes on to the next. **Room**: drag a rectangle to draw a room; drag a room to move it, its edges and corners to resize it; double-click a wall, deck or roof to open it. **Opening**: click a wall, deck or roof to open it; before the click, the opening it would add is outlined in green with what it does, and the buildings are shown as it would leave them. Drag across a rear wall to draw a window of the kind chosen on the toolbar (below). **Tunnel**: click the points of a tunnel (below). **Platform**: click the points of a platform's top (below). **Lamp**: hang lamps in the rooms (below). |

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
outside (any walkable surface of the terrain or another building's roof) lies at most half a
metre over or under a room's floor beside an outer wall, an **entrance** is cut through that wall; rooms
joined by passages that have no such ground get one where ground lies at most 1.2 m below a floor, and
none where nothing is near or where the rock stands before the wall. **Hatches** through the
decks are proposed only when asked for. There are no stairs, ladders or doors: an opening is a gap in
the mass. Behind a passage or a hatch the rear wall runs on; an entrance opens to what lies behind the
building.

With the **Building** tool, drag across empty space to draw a room. Drag a room to move it, an edge or
corner to resize it; the **Select** tool does the same. Corners snap to the [grid](#rulers-and-grid) and to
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
rear wall meets a floor or a ceiling (**Rear cove**) and a jamb in the back of each side opening
(**Jamb depth**); off, the faces are flat with a **Bevel** along the front. **Rib width** sets the
width of the platforms' supports. **Openings**
turns automatic passages, hatches and entrances on and off and sets the passages' height, the width of
hatches and roof openings and how far their edges are rounded. Each slider is one undo step. **Material** sets what all the level's buildings are cast from, a matt ceramic
with patches of four colours in its mass: the **Palette** (five of them), the **Pattern seed** (where the
patches lie), the **Patch size**, how far the other colours stand off the main one (**Pattern strength**; 0 is
one colour), the **Relief** the light sees, and the **Wear**. Its skin has large shallow cells (**Cell
size**, **Cell relief**) with cracks along their borders, and fine cracks in the glaze (**Crackle size**,
**Crackle strength**, which is also that of the large cracks) in soft zones that take **Crackle coverage** of
the buildings. They show where the sun or a lamp falls on them, most where it falls at a slant. The pattern
lies in space, so it runs over every
corner and joint and stays where it is while you lengthen a platform or move a wall; it changes only how
buildings look, and nothing is cast again. Buildings are drawn in the level's view: the front shows the cut through the mass,
every room shows its rear wall, and the tops of roofs and floors run back.

#### Windows

Windows open the rear wall of a room or a tunnel. You draw a rectangle where you want them; what is
cast in it follows from the building. In the Building tool's **Opening** mode choose the kind on the
toolbar and drag across a rear wall, or press **Add window** in the inspector of a selected room or
tunnel. The kinds:

| Kind | What it casts |
| --- | --- |
| **Mosaic** | many openings of unlike sizes that fit together like a puzzle, each in a clean frame of its own; for a tall tower draw one over its whole height |
| **Panorama: honeycomb** | one large opening, divided by ribs into a few round cells |
| **Panorama: branches** | one large opening with a rib that branches across it |
| **Panorama: long span** | one large opening for a long hall, thin forks of ribs near its ends only |
| **Clerestory** | a shallow band along the top of what is free of the wall, for rooms half in the rock |
| **Vent** | a few small blind recesses, for tunnels and rooms inside the rock |
| **Plain** | one opening with one frame |

Openings keep clear of floors, ceilings, decks, platforms, the rock behind the wall, other windows and
supports, and prefer not to lie behind a column. When any of those changes they are arranged anew by
themselves, whichever was drawn first; your rectangle stays as you drew it. The panel says what came of it
(**9 openings, fitted to what is free of the wall**), and a rectangle in which nothing could be cast is
outlined in red. A window never digs: behind a wall in the rock only a vent can be cast.

**Roof** beside the kind puts the next window into the roof of its room instead, and **In the roof** in
the inspector moves the chosen one there and back. Every kind but the vent can lie in a roof, with the
same frames and ribs, and with glass: sun and moon shine in through it, and characters walk on it. It
reaches over the front edge of the roof and as far over the back one. Of the rectangle only the left and
right side count, wherever in the room you draw it. Such a window is cast where the roof is free: not
under a room, a deck or a column that stands on it, not under rock, and not in the rounded corners. A
tunnel has none.

Click a window in Opening mode to choose it, drag it to move it, an edge or a corner to resize it;
**Delete** removes it. It moves with its room, and with a tunnel that is moved as a whole. In the
inspector, under **Windows**, the chosen one has:

- **Type**: another kind starts with the sizes that suit it;
- **Cell count** (mosaic and honeycomb; **Auto** goes by the size), **Size variety** and **Organic** (how
  far borders, outline and ribs bend);
- **Frame gap**, **Frame width**, **Rib width** (panoramas) and **Rounding**, in metres;
- **Seed** and **Next**: another arrangement; the same seed always gives the same one;
- its sides in metres, and **Remove window**.

Every change is one undo step. **File → Examples → Windows** shows every kind but the plain one in a hall, a tower, a
room with a platform and a column, a room half in the rock and rooms inside it. **Greenhouses** shows roof
windows on houses of several heights, and a room under a hill whose roof stays closed.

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
buildings' floors.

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
floors of rooms and the grid; the target is marked and named before you click. A tunnel that ends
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
no threshold), the top of a platform, the floors of rooms, the walking lines of the terrain and the
grid; the target is marked and named before you click. While you draw or drag, the slab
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
**Indoors too** also lets a column stand on a room's floor under a platform in that room; windows in the
wall behind make way for it. **No supports** keeps the slab and its joints alone.

The **Select** tool (or the Platform mode, for the selected platform's points) edits a platform: drag
a point to move it (its supports follow), a segment to move both its ends; a double click on its top
inserts a point, **Delete** removes the chosen point, or the platform when it is selected as a whole.
The inspector sets its thickness (the same however far it spans), how round a free end is below, how
far it blends into what it joins, below and above (**Joint radius**), its supports and, with **Inherit
building settings** off, its own depth and rib width; for the chosen point its position. Every change,
the supports with it, is one undo step.

#### Lamps

A lamp is blown glass held by branches of metal that grow out of the walls, the ceiling or the floor of a room.
It hangs behind the characters, who always walk in front of it, and is only for the eye and for its light:
nobody bumps into it. In the Building tool's **Lamp** mode, click near a wall, the ceiling or the floor of a room
to hang one there; a green mark shows what the click will do. While a lamp is selected, a click near another side
of its room adds a **mount** to it, up to four; **Shift** always hangs a new lamp, and a click in the middle of a
room lets the lamp go.

Drag a mount along the sides of the room, a **contact** (a small circle on the glass) to shape its balloon, or a
balloon to move it whole. The branches find their way round other balloons, platforms and supports by themselves.
What cannot be cast is not taken: while you drag, the last possible lamp stays in sight, a red cross shows where
the trouble is and why, and letting go there leaves the lamp as it was. **Delete** removes the chosen contact,
balloon or mount, or the whole lamp. A mount goes with a question when you had given it contacts by hand: who
holds them then.

The inspector lists every mount with its side and place, and every balloon with a button for each contact in the
colour of the mount that holds it: pale where the mounts take turns, filled where you decided. Press one to give
the contact to a mount. **Reset places** and **Reset holders** undo your moves and your choices separately.
**Next** beside the seed looks for the next arrangement that can be cast. **Copy into** hangs the same lamp in
another room. Below are the light (off, the glass still shows its shape), the colours of the metal and the glass,
and the shape: size, length, bend, thickness and so on. A lamp moves with its room and is deleted with it.

**Lamp view** shows all lamps finished, as **Only branches**, or in **One grey** lit from the front. **How it was
made** draws the way of every branch, in red the way it would have gone through glass, what the branches keep
clear of, and the lamp's depth. **Game distance** shows the lamp as large as the game does.

**File → Examples → Lamps in rooms** shows four lamps in three rooms, one of them off.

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
  found them, less what buildings set into the rock take, with the buildings' floors. Turn them off with **Walkable** in the Terrain tab.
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

### View

The **View** section at the top of the **Display** tab sets how the whole level is seen, rock and
buildings alike, and is saved with the level:

- **Seen from above**: the view angle. Steeper shows more of every upper face: the walkable tops of
  the rock and the floors and roofs of rooms.
- **Sun from the vertical**: where the sunlight comes from, positive from the left.
- **Default view** sets 10 degrees and a sun 25 degrees from the left.

Buildings follow a slider at once; the rock is built for the new view when it is released, as one undo
step. Characters walk the same distance behind the front of rock and of floors: both show a third
of a metre of their upper face in front of a character's feet. One light, the level's sun and ambient
light, lights rock and buildings alike, each answering by its material, and they cast their
shadows on each other: a roof or a platform shades what lies below it, inside and out, and the rock
around it, and the rock shades them. The back of a closed cave gets less of it, so that a lamp shows
there.

The **Lamp** (K) is a small light that follows the pointer over the canvas in the plane characters move
in, as if one of them carried it, to see how the relief of the rock and the buildings answers
to light. Its sliders set how far it reaches and how strong it is. It lights them as the sun does, and
they cast its shadows. On the rock it brightens along the stone's own colours. **Normal and height
relief** (H) turns the relief of buildings off, to see their colours and shapes without it.
The sun's shadows are kept and cast again where the level changes or the view moves on, the lamp's
in every frame; the rock and buildings up to about 8 m beyond the canvas on the side of the sun are drawn into
them as well, because their shadows fall into view.

**Detail**, at the bottom of the tab, sets how finely the rock is painted: **Full** (the default) about as finely as the screen shows them, **Half** at half that
resolution, **Quarter** at a quarter. Coarser detail paints faster and takes less memory;
the picture stays until the new one is ready. The game takes the same choice as `--detail`.

### Rulers and grid

**Rulers and grid**, at the end of the **Display** tab, sets what the values along the axes, the grid, the
readout of the pointer in the status line and snapping count in. Each axis has its own settings:

| Setting | What it does |
| --- | --- |
| **Unit** | metres (the world's own unit), centimetres, or a length your character was measured to have, such as JD, how far a running jump carries |
| **Snap step** | how far apart the places a drag lands on are, in that unit |
| **Major**, **Minor** | every so many units a strong and a faint line |
| **Snap**, **Values** | whether the grid catches anything along this axis, and whether its values are written |

Beside a value in another unit stands its length in metres. **Preset** sets both axes at once: World (metres),
Architecture (heights of the character), Character, Platforming (running jumps across, jump heights up),
Double Jump, Wall Jump and Precision; any other choice is Custom. Zooming out leaves lines and values out; it
never changes the step.

The character's lengths come from a file that Puppetworks writes. Foundry starts with those of the character as
the game has it, which **Export as default** in Puppetworks writes to `assets/movement`. For any other, **Movement
Analysis** on its Course page measures and saves them: enter the path and press **Load**, or pick it with
**Browse**; press Load again after measuring anew. A file that is damaged is refused, by the name of what is wrong in it, and the last good
one stays in force. Units the character has no measure for are greyed out. Metres and centimetres work without
any file, and a level never needs one.

**Origin at vertex** counts everything from a point you pressed last: a point of a tunnel, a platform or a
terrain line, or the corner of the selected room nearest to where you pressed it. The axes turn brass
meanwhile. **Global origin** counts from the world's origin again. All of this is for the session and moves
nothing that is already in the level.

Rooms, openings, windows, tunnels and platforms snap while **Snap** on the toolbar is on and **Alt** is not
held; edges and ends near by come before the grid. The Terrain tool has a **Snap** of its own, off at first:
the points of lines then land on the grid when you add or drag them. The rock's surface is drawn around a line
and is not the line itself.

### Generate a playground

**Tools → Generate Playground...** makes a whole new level for trying a character: gaps, steps, slopes, tunnels and
buildings whose sizes are shares of what that character was measured to do.

1. The character's movement profile is there from the start; load another if you like (as for
   [the rulers](#rulers-and-grid)). Its height, running jump, jump height and double jump are shown.
2. Choose the zones, one or several:

| Zone | What it tries |
| --- | --- |
| **Terrain** | a run to full speed, waves, steps of 0.25, 0.5 and 0.75 JH, slopes of 30°, 15° and 5°, bare rock |
| **Canyons** | single gaps over a pit: level, half a jump up, half a jump down, and one for the double jump |
| **Caves** | an uneven floor under a ceiling that leaves room for a full jump from its terraces |
| **Tunnels** | 2, 1.5 and 1.25 times her height, up and down, out into a jump; aside, a blind one too low for her |
| **Single Building** | a hall with a broken floor, ledges and doors on both sides |
| **Two Buildings** | roof to roof, a shaft for wall jumps, platforms out of two facades in turn |
| **Bridges** | whole, with even gaps in the rhythm of running on, with growing gaps |
| **Platforms** | one series changes only the gap, one only the landing (8, 4, 2 and 1 widths), one only the height |

3. **Range** is how far the growing gaps go, in per cent of the measure and in steps of so many points. It is a
   length, not the odds of success: a gap of 100 % asks for a perfect jump. **Seed** varies the rock, the buildings'
   widths and the colours. Without **Generate visuals** there are no supports, windows or colours; what is walked
   on is the same.
4. The line above the buttons says what would come of it, or what is still missing, and which tests the profile
   leaves out. **Generate** makes the level. Unsaved work is asked about first, and if anything fails the level
   you had stays.

The new level lies in no file until you save it, and is a level like any other: edit it, open it without the
profile. A later change of the character changes no level that exists; generate another one. Under every gap
is a floor she can climb out of, on both sides. Try it with
`build/release/bin/seed-and-sprocket level.json --spawn 1 -1`, or click where you want to start.

All zones together are about 550 m long for the game's batter. Rock can be 600 m wide, so a character that jumps
farther needs fewer zones at once or a shorter range.

## Keyboard

| Key | Action | Key | Action |
| --- | --- | --- | --- |
| V T B | tools | D | Draw mode of the Terrain tool |
| Ctrl+Z, Ctrl+Shift+Z | undo, redo | Delete | delete the selection |
| Ctrl+S, Shift+F2 | save, save as | Ctrl+O, N | open, new level |
| F, Home | fit the level | + - | zoom |
| G | guides of the buildings | K | lamp at the pointer |
| M | material channel | H | relief of buildings |
| F1 | help | Esc | cancel a gesture or dialog |

## Files

A level is one JSON file (see `prkosEngine/level/README.md`). The `buildingsV1` block holds the rooms,
openings, tunnels, platforms and how they are cast; the `lightFixturesV1` block holds the lamps in the rooms; the
`terrain` block holds the seed, the ground line, the lines and the shape parameters that differ from their defaults. The game
opens the same file: `build/release/bin/seed-and-sprocket path/to/level.json`.

What a file holds that this version does not know is neither shown nor changed: Foundry says so when the
level opens, lists it under **Preserved fields** in the Selection tab and writes it back when it saves.
That includes objects drawn with tools Foundry no longer has. Levels saved with the retired rock generator open with their walk lines converted to terrain lines.
Saving keeps their original records.

## Command line

| Option | Effect |
| --- | --- |
| `--open level.json` | open a level |
| `--capture image.png` | save the first finished frame and exit (waits for the terrain tiles) |
| `--hidden` | do not show the window; use with `--capture` |
| `--focus x y width` | capture a clean canvas centred at (x, y), `width` metres wide |
| `--view clean\|diagnostic` | what a capture shows: `diagnostic` adds the guides |
| `--channel lit\|silhouette\|albedo\|uv\|normal\|grayscale` | the inspection channel a capture shows |
| `--contacts off\|on\|joints` | the traces where buildings meet the rock: hidden, shown (the default), or with the joints by kind, how far the rock is broken (amber) and gone (white), and what is kept clear |
| `--trace` | log timings of edits and frames |
| `--version` | print the version and exit |

For example, to capture an image of a level without a window:

```sh
build/release/bin/foundry --open assets/levels/examples/rock-gallery.json --hidden --capture rock.png
```

## Grass Patch

Run `build/release/bin/foundry --open assets/levels/examples/nursery_grass_lab.json --grass-patch`
or choose **Grass Patch** from the arrow beside **Vegetation**. Select a surface or use **New** and
select a surviving walk. The range shown above the profile is the extent of the edit. One profile
covers that entire planting surface. The loader looks beside the level first, then in
`assets/vegetation`. Enter a custom `.grass.json` filename and click **Load style**.

Use the [Nursery plan tools](../nursery/README.md#grass-patch) to paint or cut the merged area.
**Exclude** reserves a rectangle even for later strokes. **Flowers** adds a sparse rear row on this
surface when global flowers are off. **Page seams** marks the 8 m and 2 m boundaries. The viewport
switch **Vegetation** is local to the editor. Select **Show in game** and save the level to make the
planting visible in play. Undo and Redo include profile changes and removal of a surface.
