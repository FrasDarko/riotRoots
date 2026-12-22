# Vegetation

The headless `prkos::vegetation` C++ target depends on core and math. Its JSON implementation is private.
It resolves a version 4 flower in a local habitat, then bakes its shape into triangles. Metres, +Y up,
root at the origin. Change frames once when connecting to world geometry.

```cpp
#include "prkos/procgen/vegetation/plant.hpp"

namespace veg = prkos::vegetation;
auto flower = veg::load("flower.plant.json");
veg::Habitat site;
site.obstacles.push_back({-1, .30, .60, .80});
auto choice = veg::resolve(flower, site);
if (auto* form = choice.best()) {
    auto mesh = veg::bake(flower, *form);
    auto pose = veg::animate(*form, {.growth = .63, .seconds = 2});
    for (const auto& vertex : mesh) {
        auto position = veg::deform(vertex, pose);
    }
}
```

The species owns a seed and source node IDs. The resolver checks stem capsules, bloom and leaf
sweeps against depth-compatible boxes before ranking the surviving forms. Each leaf has a single
parent socket. A leaf may shorten, turn or disappear according to its node permissions.
The four segment angles vary with height. Bounds on joint displacement inflate the swept capsule
for each angular interval. The test covers partial growth because a developing stem follows the same
axis and the leaves scale out from their sockets. A resolved form owns its chosen angles and branch
changes. Changing a pigment only needs a new colour bake.

Keep the mesh until its inputs change. Per frame, `animate` supplies joint transforms and the clock.
The renderer applies them to static buffers with `plant.vert`. The CPU reference `deform` is used in
the software preview and tests. The derived file from `exportForm` is a triangle list with three
consecutive vertices per face. Its layout field names the vertex attributes in order.
