# sokrat

Decides what of a large scene is prepared, when, and what is shown while it is not ready yet. It only
decides: workers, textures and caches belong to the modules that ask it (`prkos::render`), and nothing here
knows a clock, a GPU or the level format, so that every decision can be tested without a window.

| Header | Gives you |
| --- | --- |
| `prkos/sokrat/coverage.hpp` | `coverFrom`: which parts of a place each of several sources shows, without an overlap, and what is left uncovered |
| `prkos/sokrat/foresight.hpp` | `MovingView`, `stayOf`: from when to when a moving view holds a place; `MovingSpeed`: how fast its edges move |
| `prkos/sokrat/workPlan.hpp` | `planWork`: the order in which workers make what is needed, by when it is needed and how long it takes |
| `prkos/sokrat/lightSteps.hpp` | `LightSteps`: when the shadows of a light that turns evenly would lie visibly elsewhere and are cast anew |
| `prkos/sokrat/scaleSteps.hpp` | `ScaleSteps`: at what scale to make something for the screen while the view zooms, so that the last frame's can be kept |
| `prkos/sokrat/viewPath.hpp` | `ViewPath`: the way of a view to another place, out, across and in again in one movement |
| `prkos/sokrat/quality.hpp` | `QualityGovernor`: which quality setting to lower when frames take too long, whether that helped, and when to raise it again |
| `prkos/sokrat/samples.hpp` | `Samples`: a bounded store of measurements and their percentiles |

Depends on: `prkos::geometry`. No SDL. Target: `prkos::sokrat`.

## Example

A tile is late; a coarse one that holds its place stands in, cut to exactly that place:

```cpp
#include "prkos/sokrat/coverage.hpp"

using namespace prkos::sokrat;

const Source sources[]{{{0, 0, 8, 8}, 1}};   // the coarse tile 1 is 8 x 8 cells large
Cover cover;
coverFrom({2, 2, 4, 4}, sources, cover);     // the late tile's cells
for (const Piece& piece : cover.pieces) { /* draw piece.cells from source piece.id */ }
bool hole = !cover.rest.empty();
```

## Rules

- **Places are whole cells.** Tiles of all resolutions share one grid whose cell is the finest tile, so
  cutting one tile to another's place is exact: no seam, no overlap, no tolerance.
- **What is not known is not empty.** A place counts as empty only once its content was made and found
  empty; a late, cancelled or failed one is uncovered.
- **Play never depends on it.** Physics, rules and the world's state do not ask what is prepared or shown.

## Optional building occlusion

`OcclusionMask` accepts physical screen coordinates from one orthographic pass, with normalized
depth increasing away from the viewer. One opaque triangle must contain each whole padded cell.
The stored triangle must be both later in draw order and strictly nearer than the entire candidate.
Geometry that cannot supply these guarantees never writes the mask. Read
`prkos/sokrat/occlusion.hpp` for a minimal call sequence.

Only the camera building pass uses the filter. Its two immutable uploads own independent caches.
Replacing an upload or changing the segment length discards its index. An exact match on the camera
uniforms, target dimensions, depth mapping, grid and frustum runs permits reusing the compacted ranges.
A cache miss rebuilds the full grid. Capacity exhaustion retains the untested geometry. A separate
grass pass drawn after the buildings must never reuse this proof. Skin and shadow submissions always
use their original ranges.

### Meadow visibility

The Grass Lab uses the existing 28, 9 and 3 pixel thresholds with 15% hysteresis.
Meadow caps automatic detail at LOD 1. A forced LOD bypasses the cap. A reduced
quality setting may choose the coarse silhouette for distant patches. The draw
path tests expanded page bounds in level metres after clipping to the walk.
A proof must belong to the same view and depth buffer. The level renderer starts
grass with a fresh depth buffer, so the building mask cannot reject a grass page.
Leaves never enter the occluder list.
