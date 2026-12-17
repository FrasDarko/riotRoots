# geometry

Plain metric geometry shared by every generator, the level format, the renderer and the editor.
All coordinates are `double` **metres**, `x` to the right, **`y` downwards**.

| Header | Gives you |
| --- | --- |
| `riot/geometry/worldScale.hpp` | `WorldPoint`, surface sampling, point-in-polygon, mounts and module placement |
| `riot/geometry/shapes.hpp` | `Ring`, `Path` (a walkable line), `Bounds`, `Reservation`, `SolidRegion` (filled polygon with holes) |
| `riot/geometry/camera.hpp` | `Camera`, `Viewport`, `PixelPoint` — world ↔ pixels |
| `riot/geometry/perspective.hpp` | `Perspective`: the level's 2.5D view angle and sun, and where characters walk in depth |
| `riot/geometry/polygonChecks.hpp` | exact segment, ring and solid-region predicates (`intersects`, `simple`, `obstructed`, `blocksWalk`, `groundBelow`) |
| `riot/geometry/solidCuts.hpp` | cutting a box out of a solid region (`overlaps`, `cutBox`), for rooms dug into rock |
| `riot/geometry/contours.hpp` | the outline of joined boxes less boxes cut out of them (`boxOutlines`), rounded corners (`cornerCurve`, `roundCorners`) and the smooth curve of a control polygon (`smoothRing`), shared by the room and building generators |
| `riot/geometry/polygonSlabs.hpp` | decomposition of polygons with holes into trapezoids |
| `riot/geometry/daylight.hpp` | `daylight`: how much of the sky and the sun reaches the inside of rooms, tunnels and caves, through the gaps in what encloses them and their rear windows, on a lattice in the level's plane |

Depends on: `core`. Target: `riot::geometry`. No SDL: the camera is pure arithmetic.

## Example

```cpp
#include "riot/geometry/camera.hpp"

// Where is a point of the level on screen?  The viewport is measured from the window every frame.
riot::Camera camera{.center = {5, 1}, .zoom = 2};
riot::PixelPoint pixel = camera.project({8, 1.5}, viewport);
riot::WorldPoint back  = camera.unproject(pixel, viewport);    // == {8, 1.5}
```

Everything here is a value type or a pure function: nothing keeps references to its arguments and
everything may be called from several threads at once.
