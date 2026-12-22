# figures

The figures of the animation prototype (repository `playerMagic`: `src/actor/project.js`,
`src/crawler/crawler.js`) generated as skinned 3D models: the batter, her bat and the Crawler. They obey
the skin contract of `prkos/character` (README.md there) to the letter and go through exactly the path a
model loaded from a GLB takes - `BipedSkin`, `itemPose`, `CrawlerSkin`, the renderer's model pass. A skin
folder asks for one with `"generator": "batter"` (`character::skinModel`).

| Header | Gives you |
| --- | --- |
| `prkos/procgen/figures/batter.hpp` | `BatterLook` (the prototype's palette), `batterModel` (the batter of a `biped::Body`), `batModel` (her bat, from the body's bat attachment) |
| `prkos/procgen/figures/seed.hpp` | `SeedLook`, `seedModel` (a seed pod of a given length: a husk and its stem, one joint) |
| `prkos/procgen/figures/crawler.hpp` | `CrawlerLook` (palette, case, core, gears, eyes), `crawlerModel` (the Crawler of a `crawler::Rig`), `crawlerSpinners` (how its gears and rings turn) |

Depends on: `construction`, `math`, `model`, `rig`, `biped`, `crawler`. Target: `prkos::figures`. Pure and deterministic:
no clock, no files, no globals. A model takes a few milliseconds; make it once, when the character loads.

## Example

```cpp
#include "prkos/procgen/figures/batter.hpp"
#include "prkos/procgen/figures/crawler.hpp"

using namespace prkos;
biped::Body body(biped::defaultBodySpec());
model::Model her = figures::batterModel(body);          // about 11 000 triangles, 63 joints
model::Model bat = figures::batModel(body);
model::Model it = figures::crawlerModel(crawler::build({}));   // about 10 000 triangles, 39 joints
```

## How they are made

Everything is built from closed surfaces ([shared constructions](../construction/include/prkos/procgen/construction/mesh.hpp)): lofts through rings, surfaces of revolution,
convex hulls, prisms, tori. Each point carries the joints it follows; normals are smooth across edges
flatter than a crease angle and hard across sharper ones (the head's hulls, the case, the gears); one
part per material, flat base colours.

- **The batter** is made from the body's own description (`body.spec()`): the torso's sections, the
  limbs' rings, the head's sections, the feet and toes, the crest, the fingers, all in the bind pose
  (`biped::bindPose`). Another `BodySpec` makes another figure. The joints are the 22 bones', thirty finger
  joints (`thumb1_R` ... `pinky3_L`, modelled straight) and one per spike of the crest (`crest1` ...). Each
  limb is one tube through its rings, blended between the bones over its joints (hip, knee, shoulder,
  elbow, wrist, the spine, the neck), so a bent joint does not open.
- **The bat** is its attachment's profile turned about +Y, from the knob's face to the round end.
- **The Crawler** is made in its rig's neutral stance (`crawler::neutralPose`) from the rig's lengths and
  radii and the look's case, core, gears and eyes, scaled by the rig's size.

## Where it differs from the prototype

- The prototype paints convex hulls of rings with outlines, part by part, so a bent elbow or knee shows a
  gap between its parts. Here the limbs are continuous tubes that bend smoothly.
- Hands have four fingers and a thumb (the prototype's empty hand is one paddle, its holding hand a fist),
  so that `BipedSkin` can curl them and close them round the bat. The fingers' breadths come from the body's
  finger description; the thumb's place is the design-B skin's.
- The hips are carried a little lower over the thighs (a "seat" ring) and the shoe stands on its sole, so
  the trousers and the light band of the sole read in 3D as the painted hulls do.
- The eyes are small dark lenses in the face, always there; the prototype paints dots only on the side
  facing the viewer. Breathing (the prototype swells the chest) has no joint and is not modelled.
- The core's glass is translucent over two energy rings and a hot heart (the prototype paints a gradient
  and arcs); its glow scales the heart. An eye's light is not cross-faded: a dark lid turns over the eye
  that is not lit (`lidFront`, `lidRear`). The plates' holes are dark discs, not openings.
