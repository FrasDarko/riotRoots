# geometry

Plain metric geometry shared by every generator, the level format, the renderer and the editor.
All coordinates are `double` **metres**, `x` to the right, **`y` downwards**.

| Header | Gives you |
| --- | --- |
| `prkos/geometry/worldScale.hpp` | `WorldPoint`, point-in-polygon, collinear points merged |
| `prkos/geometry/shapes.hpp` | `Ring`, `Path` (a walkable line), `Bounds`, `SolidRegion` (filled polygon with holes) |
| `prkos/geometry/camera.hpp` | `Camera`, `Viewport`, `PixelPoint` — world ↔ pixels |
| `prkos/geometry/perspective.hpp` | `Perspective`: the level's 2.5D view angle and sun, and where characters walk in depth |
| `prkos/geometry/polygonChecks.hpp` | exact segment and ring predicates (`intersects`, `simple`) |
| `prkos/geometry/contours.hpp` | the outline of joined boxes less boxes cut out of them (`boxOutlines`) and the smooth curve of a control polygon (`smoothRing`), for the building generator; a ring with fewer points, within a tolerance of its own for every edge (`simplifyRing`) |
| `prkos/geometry/polygonSlabs.hpp` | decomposition of polygons with holes into trapezoids |
| `prkos/geometry/polygonBooleans.hpp` | union, difference and intersection of polygons of any angle with a label kept on every edge (`combine`), point-in-region (`covers`), and a polyline trimmed by a region (`trimPath`), for the tunnels of the building generator; for many queries of one region the same answers at the cost of what lies near the query: `SegmentCutter` (segments, by the rings' boxes) and `RegionIndex` (points, by rows of edges) |
| `prkos/geometry/daylight.hpp` | `sampleDaylight`: how much of the sky and the sun reaches each place, on a lattice over the dark ones, and `Daylight`, its result |
| `prkos/geometry/planeField.hpp` | fields on a square grid: `distanceField` of rings, `contoursOf` a level of a field, so an outline moved inwards or outwards; rings with their points `evenly` apart or `thinned` |

Depends on: `core`. Target: `prkos::geometry`. No SDL: the camera is pure arithmetic.

## Example

```cpp
#include "prkos/geometry/camera.hpp"

// Where is a point of the level on screen?  The viewport is measured from the window every frame.
prkos::Camera camera{.center = {5, 1}, .zoom = 2};
prkos::PixelPoint pixel = camera.project({8, 1.5}, viewport);
prkos::WorldPoint back  = camera.unproject(pixel, viewport);    // == {8, 1.5}
```

Everything here is a value type or a pure function: nothing keeps references to its arguments and
everything may be called from several threads at once.
