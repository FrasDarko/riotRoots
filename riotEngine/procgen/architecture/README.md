# procgen/architecture

Generates buildings from functional regions. The designer draws a rectangle and gives it a purpose
(hall, workshop, store…). This module plans the rooms, walls, floors, roofs, openings and facade
panels that fit the space, the supports and the ground around it.

| Header | Gives you |
| --- | --- |
| `riot/procgen/architecture/architecture.hpp` | `Region` (authored intent), `Site` (everything one connected group of regions depends on), `organize` (the generator) and `Plan` (its result, with the reasons for every decision) |
| `riot/procgen/architecture/roomEnvelope.hpp` | space-first rooms: their authored boundary edits and the generated shell |
| `riot/procgen/architecture/roomShape.hpp` | the shape of a room's shell around its functional space: one parametric generator and its presets |
| `riot/procgen/architecture/tunnelShape.hpp` | a tunnel's own lines: its eased floor, a ceiling over it by its own profile, the clearance and the flares at its mouths |
| `riot/procgen/architecture/roomBoundary.hpp` | the thickness a room boundary takes for its span, shared with the editor's inspector |
| `riot/procgen/architecture/architectureSkins.hpp` | appearance assignments (skins) on stable owners, kept apart from structure |

Depends on: `riot::structure`. No SDL, deterministic. Target: `riot::architecture`. All coordinates
are metres, +X right, +Y down.

## Example

Usually `riot::ConstructionIslands` (in `level`) builds the sites and calls the generator. Directly:

```cpp
#include "riot/procgen/architecture/architecture.hpp"

riot::architecture::Site site;
site.seed = 37;
riot::architecture::Region hall;
hall.id = u"hall-1";
hall.bounds = {.left = 0, .right = 12, .top = 2, .bottom = 8};
hall.purpose = "hall";
hall.envelope.emplace();                       // a physical room, not a framed facade
site.regions.push_back(hall);

riot::architecture::Timings timings;
riot::architecture::Assembly result = riot::architecture::organize(site, nullptr, timings);
for (const auto& decision : result.plan->decisions) {
    std::puts(riot::architecture::explanation(decision.reason)); // why a room is shaped as it is
}
```

Pass the previous `Assembly` as the second argument to reuse roof frames whose inputs did not
change.

## Ways in

Every room is planned with a way in. A side wall gets a door wherever walkable ground, a route or
another room's floor lies at its threshold; rooms that share a wall get a door in it. A group of
connected rooms that still has no way in gets one door on the side with the smallest step down
outside. Only a designer's explicit `closed` can leave a room without one, and the plan says so
(`room-no-entrance`).

Every door at floor level is a powered split door. Its frame is in the shell: a drive housing over
the doorway (`<side>-door-head`) and a threshold no more than a centimetre proud of the floor
(`<side>-door-sill`). Its two leaves are published apart, in `Building::doors`: they fill the
wall's section, meet at a stepped seam halfway up, and slide up into the housing and down into the
threshold. Each leaf carries its closed outline and the `travel` that opens it fully; a runtime
moves it (`riot/runtime/doorMotion.hpp`) and the renderer clips it to the door's `aperture`. None
of it is ever collided with: the doorway stays clear for movement.

A door to the outside also gets a landing (`<side>-landing`): a walkable slab through the wall's
section to the edge of the room's cut, where the ground outside is clipped. When that ground is up
to half a metre higher or lower, the landing slopes to meet it, so a runner crosses the threshold
without a gap or a step. A wall between a room and a tunnel belongs to the room, whichever side
the tunnel is on, so that doorway gets a door too. A door between rooms whose floors differ gets a
ramp (`<side>-stair`, rising 0.6 m per metre) from the higher floor at the wall down into the lower
room; only where that room is too short for a ramp of 45 degrees does the step stay.

## Shape

The drawn rectangle is a room's functional space: the volume kept clear for movement. Its shell
stands around it (`roomShape.hpp`): one parametric generator whose presets — rectangular,
trapezoid, asymmetric, vaulted, leaning, irregular, composite — are only sets of its parameters.
Walls lean and bow, the roof rises, pitches and curves over the space with its slab clear above
it, and corners round where they can without entering the space. The floor stays flat unless the
designer gives it its own walking line. A room left on `auto` takes its preset from its purpose
(halls vault, workshops pitch, towers taper) and varies it by the level's seed, so the same level
always builds the same rooms.

The parameters stand for a list of control points (`shapePoints`); a designer who moves one keeps
the whole list, which then replaces the parameters. Whatever the outline, `shapeOutline` pushes it
back out of the space.

The surroundings limit a shape (`ShapeLimits`, `src/roomSupport.cpp`): a side or roof another room
shares stays plain where it is shared (beside a room whose roof stands well below this one's, the
wall stands upright only up to the other's roof and eases into its shape above it), a room keeps
half the gap to a neighbour or a protected space, a walk along the roof keeps it flat and one over
it keeps the roof under its tread, and a walk that ends at or runs through a wall above the floor
keeps that wall upright so its deck still meets it. A neighbour limits nothing else: a room keeps
its roof beside a taller one. A room that is not built (unsupported or refused) limits nothing; the
rooms near it are fitted again without it. A framed region on the gameplay plane takes a room's
space only by enclosing all of it; one over part of a room is refused (`room-owns-space`). A room dug into
rock takes only as much of its shape as the rock over it allows (`riot/level/excavation.hpp`); one
whose shape would still reach into ground beside it falls back to less of it and says so
(`room-shape-limited`).

## Tunnels

A tunnel is not a room bent to fit (`tunnelShape.hpp`). Its floor follows the path it was dug along,
curved, straight or segmented where the slope changes, with no step. Its ceiling is drawn over that
floor by its own profile — following it, level, arched or in straight segments — never closer to it
than the clearance, and rises towards each mouth by a flare over a transition length, so the tunnel
widens where it meets a room or the open air. The tunnel's floor and roof are locked to those
lines; it is 1.8 m deep whatever its length. The designer's settings are kept by the tunnel's
identifier (`riot/level/levelDocument.hpp`, `tunnelsV1`); a tunnel they would push into another
room, or up through the ground, is dug plain instead.

## Frame and infill

The visual layers stand behind the gameplay plane and never change collision or the clear space.
The structural frame (`FrameDesign`, `src/structuralFrame.cpp`) is a row of ribs between a room's
floor and its ceiling, in front of its rear wall (`RoomRole::Frame`, 0.8 of the room's depth). Each
rib is a column that flares into the floor and into the ceiling in quarter-ellipse haunches; a
`post` flares a little, an `arched` rib springs into arches towards its neighbours, a `braced` one
carries a curved brace up to the ceiling. Ribs stand at about the spacing, each moved, leaned,
bowed and sized a little by the level's seed, and are tied by a beam under the ceiling and a sill on
the floor. They keep clear of the rear windows and inside the shell. The terrain embedding tucks the
ribs into the ceiling and, through `Building::embeddingM`, sets how far the rock laid over the shell
reaches across it (`riot/level/earthworks.hpp`). On `auto` a tunnel is arched
every 2.4 m and a room at least 7 m wide gets posts every 4.8 m. Where a tunnel meets a room it ends
in one heavier portal rib and keeps its other ribs clear of the room's wall, which frames the
doorway with it (`TunnelDesign::autoJunction`).

The infill (`InfillDesign`) fills the rear wall between the frame: its panel joints follow the panel
spacing, its windows are as wide in all as the window density asks — one in the middle or up to
three spread along the wall — and where its coverage is less than whole, recessed bays
(`rear-reveal`) at the joints show the frame behind. A renderer draws frame members darker and
flatter the further back they stand.

## Organic contours

A room is cast organically unless its design turns `organicContours` off (`roomEnvelope.hpp`):
each load-bearing wall springs into its roof in a haunch that stays above the functional space,
flares outward at its foot where it stands on the ground, rounds its free eave and the edges of its windows; slabs round their free ends. Then its
free outer faces swell like a cast or grown shell (`swellExterior`): walls bow out, the underside of
a raised floor bellies, a roof nothing stands on rises to a gentle crown off its middle (a quarter
of a metre at most, so the roof reads as cladding, not a mass), and over that the surface
undulates by smooth noise. It only ever adds material, up to about half a metre, and tapers
to nothing where a face meets another piece, another room, rock, a doorway or protected space; how
much and where the crown stands vary from room to room. Nothing that bounds the walkable interior
moves, a floor keeps its walking line, and a haunch, a foot or a swell gives way to anything it
would run into.

Touching organic rooms grow together where they leave a re-entrant corner (`joinRooms`,
`src/roomJoints.cpp`): a lower roof, or a roof running on past the room that stands on it, meets the
other room's wall in a concave round, a cove; a higher floor, or one overhanging the room under it,
is carried into the other's wall by a bracket under it. Each is a `joint` piece of the room whose
roof or floor it lies on, as deep as the shallower room, up to three quarters of a metre round and
a little different at every corner. It fills against the faces as they were cast and keeps out of
every space, doorway, opening, protected space, rock and walk; a roof a walk runs along gets none.

## Supports

A room stands on what lies at its floor: ground, a bed, a route, rock left under a dug room, a
mount or another room's roof. A bed under the room is drawn as its `footing`, its free ends rounded.
A side that nothing carries at floor level gets a prop (`<side>-bearing`, `src/roomProps.cpp`) down
to the nearest receiver below: a bed, a route or the roof of a built room no walk runs along, no
further down than 5 m or 0.46 of the room's span. Its trunk is a deck column's (`riot/procgen/structure/sections.hpp`),
standing inside the corner with a flared foot, and forks a little above its middle into limbs: one
out to the wall's face, a long one in under the floor, a short one between them, and a twig that
springs from the long limb further in. Each limb leaves the fork leaning towards its tip and
arrives upright under the slab, its head flaring into it like a capital; trunk, limbs and the sill
under the wall are fused into one casting, so the forks are filleted. Where, how high and how far
each limb leans varies from prop to prop. It drops a limb that does not fit, and tries a place
nearer the corner, before it gives up; nothing it casts may enter another room, a protected volume,
the ground or a runner's headroom over a route. A receiver less than 1.1 m under the slab gets a
pedestal under the wall instead, its foot flaring both ways. A prop is 0.9 m deep and shows no tops.

A side no prop can carry rests on the wall of a built room beside it, where that wall stands above
the floor and runs on below its slab: the floor is carried into the wall like a beam into a pier,
and `joinRooms` casts the bracket under it. So a bridge between two towers stands on a roof under
it where it can, and on the towers' walls where it cannot; with a tower on one side only, it does
not stand.

## Depth

A room reaches back from the gameplay plane by `Building::wallDepth`: from its purpose and width
(passages shallow, halls and workshops deep, 1.6 to 4 m), or the designer's `depthM`. Once every
shell is final, `exposeTops` (`src/roomDepth.cpp`) gives each piece its `depthM` and its `tops`:
the parts of its upper edge that no physical piece as deep as it rests on and no rock covers. A
renderer draws each top as a face running back, so a room reads in depth the way the terrain does.

- A piece shared with another room is as deep as the deeper of the two.
- A top inside a room is that room's floor (`inside`) and ends at its rear wall; outside it is a
  roof or a wall's cap.
- A doorway is 1.4 m wide (`SlidingDoor::depthM`, never more than either room). Its floor — the
  landing, the ramp, the wall under the door or the floor that runs into it — is only that deep;
  past it the wall stands to full height.
- A dug room's roof under the rock it was cut from has no top.
- A shallower piece of the same room, or of a room standing on it, leaves a top whole: a prop, a
  stair or a shallower room is drawn over the face's front, and the face shows behind it.
- A prop is 0.9 m deep at the front. Under a room deeper than two props, standing on the roof of
  one, it stands again at the back of both (`rearRowM`), 0.2 m in from the shallower one's back.
