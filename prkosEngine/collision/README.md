# collision

A level as the things that move in it see it: a 2D profile that answers "is this point inside?", and
the questions built on that answer.

| Header | Gives you |
| --- | --- |
| `prkos/collision/solidQuery.hpp` | `SolidQuery`: a borrowed reference to anything that answers `bool(x, y)` |
| `prkos/collision/surface.hpp` | where the surface is on a line, which way it faces, how far the level is along a ray or round an arc |
| `prkos/collision/solidMap.hpp` | `SolidMap`: an occupancy bitmap filled from polygons, with the ground under a point |

Depends on: `prkos::math`. Target: `prkos::collision`.

## Example

```cpp
#include "prkos/collision/solidMap.hpp"
#include "prkos/collision/surface.hpp"

prkos::collision::SolidMap map(1200, 400, 2);
map.fill(polygons);                                          // closed outlines, y down

if (auto top = map.groundAt(x, feetY)) { /* the ground under a foot */ }
if (auto wall = prkos::collision::rayDistance(map, {x, y}, {1, 0}, 40)) { /* a wall within 40 units */ }
```

Lengths are in the caller's unit. The probes step in half units and refine to 1/32 unit, which suits
the characters' game unit of 4 cm. The surface functions are checked against the animation prototype
they were ported from (`engine.collision.surface`).
