# rhizome

Surfaces something can grow over, and moves along them. Namespace `prkos::rhizome`. A tip that grows stands on a
building the way an insect does: it goes up a wall, round its rounded corner and along the ceiling, round behind a
rib, and never through glass or through the air to what only looks near.

| Header | Gives you |
| --- | --- |
| `prkos/rhizome/surface.hpp` | `Shape`: one rigid thing as patches (planes, sweeps, small meshes) joined edge to edge, with its regions, portals and the ways between them; `ShapeBuilder` puts one together and reports what does not fit |
| `prkos/rhizome/buildingShape.hpp` | `shapeOf`: a cast building as a `Shape`, with the undersides and backs the view never shows |
| `prkos/rhizome/walk.hpp` | `Surfaces`: the shapes that stand in a level, moved, shut or touching each other; `evaluate`, `project`, `pick`; `trace`: a move of a length over them, tried and not yet taken |
| `prkos/rhizome/route.hpp` | `Route`: how far it is over the surface from anywhere to one goal, and which way next |
| `prkos/rhizome/sense.hpp` | `sense`: which way a surface runs at a place, whether it closes round itself, its nearest edge or corner |
| `prkos/rhizome/trail.hpp` | `Trail`: the line that was grown, in pages of one owner each |
| `prkos/rhizome/appeal.hpp` | `Appeal`: how well a surface shows to who looks at the level, 0 to 1 |
| `prkos/rhizome/occupancy.hpp` | `Occupancy`: how much of a plant lies in every small cell of its surfaces |
| `prkos/rhizome/growth.hpp` | `Growth`: one tip with its clock, its states and its choices; `GrowthRules`, `Preferences` |
| `prkos/rhizome/plant.hpp` | `Plant`: a main stem with side branches of up to four orders; `Branching` |

Depends on: `prkos::buildings`, `prkos::geometry`, `prkos::math`. No SDL, deterministic. Target: `prkos::rhizome`. Metres in a shape's
own frame, x right, y down, z away from the viewer; normals point out of the solid.

## Three kinds of patch

- **Plane**: a flat face with holes. A move is a straight line to the first edge it meets, found in a grid over the
  edges, so that a slit narrower than the step still stops it.
- **Sweep**: a cross-section that travels along a line and changes on the way: ribs, roundings, coves, floors. The
  move solves the surface's own metric at the start, the middle and the end of each piece, and ends pieces where the
  line passes from one stretch of the sweep to the next.
- **Mesh**: triangles with their neighbours, for the few places neither describes.

Two edges are joined when both patches say so: they have the same two ends. Nearness in the picture or in space
joins nothing. An edge that is not joined says why it is closed (`Closed`).

## Lengths

A move covers its length on the surface and nothing else: what is left at an edge goes on behind it, and an arc
counts as an arc although the line that is drawn cuts it short (by no more than `WalkLimits::errorM`). A direction
goes over an edge as if the two faces were unfolded there: its part along the edge stays, the rest turns with the
surface.

What leads nowhere stops a move from either side, so that there is no slipping out of a patch where two such edges
cross.

## Growing

`Growth` runs on fixed ticks. Each tick owes a length (rate x time) and pays it with moves; what its moves of one
tick can not cover stays owed and is counted (`GrowthCost::unpaid`), so that no border is ever skipped to keep up.
While it waits, whatever for, it owes nothing. The wandering is noise over the length grown, not over time or
calls: whoever looks on, and at whatever frame rate, changes nothing.

It chooses a direction every `decideH`. A fan of candidates is ranked by the pulls of `Factor`, each a direction
with a weight; the best two are tried in full with `trace` and the better one is the next move. A candidate that
does not lead on is out whatever it scores. When all are, it follows the border it met, then turns more sharply
than its rules allow, then says `Blocked` and at what.

With a goal, `Route` searches once, from the goal outwards over the gates on the portals, and again only when the
ways change. Growing then costs a look at the gates of one patch: the tip heads for the next gate of the way, over as
many rooms as lie between, and how far it still is counts from the tip to that gate and on along the way. It may
lead away from the goal for as long as it likes. In a joint, whose triangles no straight line crosses, the distance is
spread over them corner by corner when the tip arrives there. Distances are those over the surface: what is near
through a plate is far.

It has to come nearer to the goal over the surface, or it stops. The nearest it ever was is never forgotten, so
that going round is not taken for getting on. Its last 64 places, `footprintH` apart, lie in a ring: a direction
that leads along one of them loses score. When it has grown `patienceH` without headway it tries, once each and in
this order (`Recovery`): to listen less to its own nature, to nothing but the goal, and to another way, which does
without the gate it did not get through (`Growth::trouble`). After the third it is `Dormant` and grows nothing until it
gets another goal, a turn, or a change that makes its way another one. Only the other way costs a search, one for a
goal, and one more when that did not lead there either; no step does. `NoRoute` is for what the graph says can not be
reached, and comes at once, with nothing grown for it.

A screw round a rib goes round on purpose. While `wrap` pulls on something closed, patience lasts for more than a whole
turn, and after that a screw is nearer by its pitch. Growing freely, there is nothing to be held to, and nothing of
this applies.

What stands in the way on a patch (a window, the foot of a jamb, the end of a slab) has gates of its own beside its
corners: they lead over no portal, only round it (`Gate::portal` is none). So the way through a passage goes round the
jamb at its back, and one to the far side of a window round the window. What sees gates and is led nowhere by them is
cut off. Only a place from which no gate can be seen at all has to guess how far the next one is.

When things move, only what touches is looked at again. A line that lies across two things that part stays on
both, with nothing drawn between them, and its tip waits as `Suspended`. A thing that was built anew takes the
line over (`Growth::rehome`) if the same patches lie in the same places; if not, the tip waits rather than jump.

Memory is taken when a `Growth` is made. Planting, growing and winding allocate nothing; `Route::find` does.

## Branching

A `Plant` is a main stem, which is a `Growth` like any other, and side branches with a `Growth` each. The main stem
never looks at the others: with branching on, off or full it grows the same line to the bit. It alone has the goal.

- A chance to branch comes at every whole multiple of `Branching::spacingH` along a branch, however long its moves
  are. Whether it is taken is a number made from the seed, the branch's key and the count of the chance, so that
  neither the frame rate nor the other branches change it. A chance that is missed does not come back.
- At a chance that is taken both sides are tried with `trace` at exactly that place; the side whose turn it is has it,
  unless the other is clearly freer. No side, no branch (`Refusal::NoWay`). The child moves from the next tick on.
- Side branches grow freely by the rules of the stem, at their own rate. They keep from their own last places and
  from the tips near them (`GrowthRules::apart`); going round in one place ends them. Lines that are long done are
  not looked at: they may be crossed.
- Tips take turns, one move each, within `Plant::sideMoves` for a tick, and the next tick begins where the last one
  had to stop. Over `Branching::mostTips` the oldest grow and the rest are held; what is held owes nothing.
- A change of `Branching` counts from now: another spacing from where each tip is, and nothing after the fact.

`setBranching` takes the memory for as many tips as may grow; ticks allocate nothing. The line of a branch that is
done moves to one store for all of them. When that is full there are no more branches, and nothing old is given up.

## Preferences

`Preferences` shift which of the ways that lead on a plant takes; all its tips have the same. They close nothing: a goal
behind a roof is reached over the roof. With both at 0 nothing is looked at and the line is the same to the bit.

- **Wall affinity** goes by `Appeal`: what a surface is (rear walls, frames and ribs before slabs, slabs before roofs
  and sides, backs last), how far it faces the viewer, and whether it lies behind the characters. It belongs to the
  level and follows no camera. Freely a tip judges what lies ahead along the bend it would begin, not only the next
  move; it is warned of an edge with something worse behind it before it is too late to turn, and drawn a little to an
  exit near by that leads to something better, also when that is one surface further on. With a goal, a way costs up
  to `Route::mostToll` more than it is long where it shows badly. Headway is measured by that cost.
- **Saturation** goes by `Occupancy`, the length in cells of a fifth of her height: once across a cell is no crowd, four
  times is a full one. Winding round a rib is no crowd either, going round in one place is. Nothing is counted while
  nobody asks; when somebody does the whole plant is counted once, and after that each move as it is made.
- A tip that gets no nearer to its goal listens less to both, as to all else. The recovery is the same as without.

What takes memory happens between ticks: the table of cells once, what lies beside the gates once for an instance.

## Buildings

`shapeOf` works from the numbers a building was cast with (`prkos/procgen/buildings/shell.hpp`): the rings of its
section with their roundings and coves, and the surface of the ribs in its windows. The mesh that is drawn is never
read. Ribs become sweeps along the middle line between two panes; where ribs meet, a small mesh takes the place of
the joint, cut from the same surface.

- A platform's slab is cast into the section of its building, so its top, underside and ends are strips like floors
  and ceilings, of its own (`Region::owner`), and its front edge lies in the front. Its foot is taken out of the
  rear wall it runs back to: what lies inside the slab is no surface, and round the foot the wall and the slab are
  joined. Were a slab to end before the wall, the wall would go on behind it.
- Supports are no surface yet. Where one carries a slab or stands on a floor of its own building, its head and its
  foot are closed; a foot on another building or on the ground is not known here.
- The backs of slabs that stand free outside are not described: their rear edges are closed.
- A rounding is drawn in where it would run into another one: in a corner tighter than itself, on a wall thinner
  than two. The picture lets the two pass through each other there, over a few millimetres.
- Rooms and tunnels as deep as each other share one rear wall. Where it ends while the section runs straight on, at
  a way out or at the open end of a tunnel, the section gets a point there, so that floor and ceiling are joined to
  it up to that place. A tunnel of another depth has a wall of its own, joined to its neighbours over the floor and
  the ceiling.
- What stands in a doorway may part a surface in two. The jamb at its back leaves a strip of the lintel behind it to
  which nothing leads: a goal there is `NoRoute`, not a way round.
- Behind the upper corners of a doorway, where it meets the rear wall, the cove of the wall folds over itself for
  some centimetres. The view never shows that corner. `rhizome-tests` (GEO-06) keeps it from growing.
- `ShapeReport::problems` is empty for every building of the example levels, and `rhizome_building_tests` keeps it
  so: on each, moves from thousands of places, any way, end where they should, and a tip gets through its joints
  from each rib to each other.
