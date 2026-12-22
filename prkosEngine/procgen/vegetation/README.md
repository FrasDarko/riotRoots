# Vegetation

The headless `prkos::vegetation` C++ target depends on core, math and construction. Its JSON implementation is private.
It resolves a version 4 flower in a local habitat, then bakes its shape into triangles. Metres, +Y up,
root at the origin. Change frames once when connecting to world geometry.

[assembly.hpp](include/prkos/procgen/vegetation/assembly.hpp) gives the editor a hierarchy
of stem, leaves, flower head, petals and centre. The same generator records triangle ranges and
attachment vertices at both resolutions. Leaf node numbers and one-based petal slots identify
overrides. The versioned assembly embeds the v4 species, shared recipes and local overrides.
An optional centre specifies a stamen count, pistil radius fraction and pistil colour.
The detailed 2D and 3D views use the same seeded attachment positions. At small scales
the centre reduces to two discs. Older documents keep the original florets.
Anatomical leaves use seeded variations of reach, angle and pigment based on the plant
and leaf slot, with length and tint also influenced by attachment height. Passing the material
table to `assemble` bakes layer colours into the 2D mesh at preparation time.
It is a separate open-ground preview. Local edits are outside the habitat clearance calculation.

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

## Vegetation fields

`field.hpp` separates reusable meshes from placements. `makeLibrary` resolves open-ground forms,
then builds full and reduced meshes with common joints. `exportLibrary` writes format version 1
of `prkos.vegetation`. `loadLibrary` checks the format, generator, species, bindings, grass profile
and triangle data. A library contains no camera, terrain or runtime state.

Both resolutions keep each leaf and petal tip, opening time and flutter phase. The reduced mesh
samples the same curved outlines with fewer triangles and omits the folds and individual pollen
grains. Existing libraries keep their baked geometry. Export a library again to use the new shapes.

```cpp
auto library = veg::loadLibrary("meadow.library.json");
auto surfaces = veg::meadow();
auto field = veg::plantField(library, surfaces);
veg::View camera;
auto visible = veg::select(field, camera);
```

Supply one left-to-right polyline per uninterrupted support, in world metres with positive Y down.
Each knot gives the available height. Start another surface at a gap, owner or depth change.
Variation uses the seed, owner, surface and plane. The arc coordinate runs continuously across
8 m cells. Shared strip sections carry three grass rows plus a soil endpoint. The moss atlas stores
128 × 128 R8 texels per 8 m of arc with identical boundary samples. Each field fits at most 4,096
pages. The reference scene keeps all three grass representations resident for instant comparison.

For actual terrain, `fitTerrain` samples clearance to the rock and building edges above each knot.
A rectangular clearing breaks the grass and moss indices at its boundary and skips roots inside.
The remaining stations keep their original arc coordinates. Coverage uses seeded half-metre groups.

For a single assembly or a garden manifest, `loadGarden` prepares the two projections and the
corresponding 3D rigs in the same order. Only visible close roots need a `Motion` state. The level
renderer enters 3D at 128 projected stem pixels per root and returns to the field below 112 pixels.
This keeps the selected projection stable while zooming. Baked libraries use the field alone.

Keep one view per camera. Selection visits indexed cells within the view expanded for adult reach.
The ground, back and front scales are 1, 0.64 and 1.18. Nominal grass heights below 15 pixels use
strips, from 15 to 80 use tufts and above that use blades. Flower prototypes switch at 80 pixels.
Below about two pixels across the largest bloom on a plane, one band replaces the individual
meshes per uninterrupted patch. A band's colour is the diameter-weighted average petal pigment
mixed into grass green by summed diameter divided by support length, clamped to full coverage.
The band follows the original terrain knots. Coverage is estimated without tracking overlaps.
The range is split at planting gaps. Override
the automatic choice via `View::flowerDetail`. The `economical` flag scales automatic thresholds only.
Thresholds use 10% hysteresis. Four radial contacts share world space with the wind and act only
on the matching plane. Growth uses the original surface arc, independent of the selected mesh.
