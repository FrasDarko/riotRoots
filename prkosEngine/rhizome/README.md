# rhizome

Surfaces something can grow over, and moves along them. Namespace `prkos::rhizome`. A tip that grows stands on a
building the way an insect does: it goes up a wall, round its rounded corner and along the ceiling, round behind a
rib, and never through glass or through the air to what only looks near.

| Header | Gives you |
| --- | --- |
| `prkos/rhizome/surface.hpp` | `Shape`: one rigid thing as patches (planes, sweeps, small meshes) joined edge to edge, with its regions, portals and the ways between them; `ShapeBuilder` puts one together and reports what does not fit |
| `prkos/rhizome/walk.hpp` | `Surfaces`: the shapes that stand in a level, moved, shut or touching each other; `evaluate`, `project`, `pick`; `trace`: a move of a length over them, tried and not yet taken |

Depends on: `prkos::buildings`, `prkos::math`. No SDL, deterministic. Target: `prkos::rhizome`. Metres in a shape's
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
