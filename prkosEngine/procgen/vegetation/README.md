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

## Composed meadows

The optional `meadow` array in a [garden](../../../assets/vegetation/meadow.garden.json) supplies one
recipe for the beds that have flowers enabled while global flower planting is off. Other gardens
retain their sparse back row. Each zone starts at `startM` metres along the bed. The first starts
at zero, starts must be at least 0.25 m apart and the final zone extends to the end of the bed.
Height (relative to the grass profile), density and bloom range from 0 to 1. Warmth ranges from
−1 to 1. Provide one nonnegative weight up to 100 per assembly, in manifest order, with a positive
sum. The loader normalises each row. A single zone is enough for a uniform recipe.

[Meadow::sample](include/prkos/procgen/vegetation/meadow.hpp) blends adjacent zones and samples
warped noise in local arc and fractional depth. The level seed, terrain seed, walk and bed ID
determine the pattern. Moisture affects vigour. Density affects grass crowns, cover and flowers
without changing a single painted mask bit. All grass detail levels sample the same fields.

After the patch mesh is ready, `composeMeadow` scatters centres with a minimum spacing, then
plants clustered species and outliers. It tests the exact brush samples, gaps, clearance and
the projected grass silhouette before ranking flower heads for overlap across both planes.
On the rear half of a bed, the middle and rear flowers reach up to 1 and 1.2 m respectively.
On the front half they reach up to 0.55 m. The projected test estimates visibility at rest.
Wind and contact still move the plants.

`plantField` packs the accepted sites into the usual cell and species ranges. For meadows
the distant bands group nearby heads in half-metre bins. The compiled grass and flower buffers
are shared by all cameras. A new recipe, seed, terrain or painted bed requires a new preparation.

## Grass patches

[grass.hpp](include/prkos/procgen/vegetation/grass.hpp) consumes the authored
`prkos::grass::Bed` and a measured final walk. Unlike the local botanical model, these points use
world metres with positive Y down. At arc length s, depth d runs from the front towards the
rear. The runtime supplies the half span from `walkFrontM`. Project once at the walk height plus
`halfSpan * (1 - 2*d/width)`; `Bed::front` moves the front half as much further forward, for grass out to the very
edge of a plate (the front row's roots stand in the middle of its band, a hand's breadth behind it). The terrain conversion remains in the level module.

`Patch::rebuild` replays chronological 4 by 4 sample masks, calculates chamfer distances across
8 by 2 metre pages, then builds a clipped base and three indexed strip variants. `append` and
`rasterize(&changed)` followed by `mesh(false)` preserve distant slices. A slice joins all depth
pages before matching intervals. The RGBA8 mask stores coverage, the smoothed edge factor,
canopy shade and root contact. After all dirty slices have their final geometry, nearby
LOD 0 roots stamp two soft ellipses across the slice and its one-cell gutters. Overlaps
take the maximum. All detail levels use the same shadows, even when only the base is visible.
The renderer owns the device buffers, translated placement and clock. The fourth detail level
uses the base alone. Profile changes affect the brush, mesh, atlas or uniforms according to
`parameters()`. Repeat length affects both the atlas and the mesh.

Each connected row is divided into staggered bins along the surface arc. A height-weighted
sample inside each occupied bin anchors a complete crown. A page reads one bin beyond
its boundary and owns only the roots inside it. The outer leaves may extend beyond the
painted footprint. Walk limits and explicit bed gaps constrain their reach. At close range
two rows render in front of the walk and one behind it. The inner front row covers
one quarter of the bed with a maximum width of 0.375 m. Normal detail divides at
half depth and distant detail uses a single row.

Each root stores its distance from the walk in metres as well as its normalised
depth. This lets the vertex shader restrict actor contact to 0.24 m or 18% of
the local width on either side of the walk, whichever is smaller. Wind acts on
every row independently of contact. The renderer samples motion every 40 ms
and lets a released crown recover over 0.60 seconds without a mesh upload.

All profiles use the same generator. Each crown grows in small bunches that share a
direction and bow. Individual leaves twist and vary in width, light and curvature.
A depth sample per subpixel resolves overlapping blades and short contact shadows.
Editing blade count, spread, tip drop or undergrowth leaves the roots and triangle count
unchanged. The shader blends fractional coverage at the contour. Within each page,
indices are sorted back to front once when the mesh is built.

Version 4 adds the soil colour and ground controls. Earlier profiles use the default
ground settings. The renderer packs the four painted PNGs in `assets/vegetation/ground`
into one shared 2048 × 2048 sRGB sheet with mipmaps. Local arc and bed depth anchor
the texture to moving surfaces. Ground edits only change fragment uniforms.

Versions 3 and 4 store six independent 768 × 512 RGBA8 layers. Red holds coverage. Green, blue
and alpha hold leaf tone, local depth and fold direction multiplied by coverage. Each
layer has its own mip chain down to 1 × 1. A profile stores each layer as a hex string
with transparent runs encoded by a dash and a four-digit hex pixel count. The loader
checks the content hash before publication. It validates old R8 and RG8 data before
regenerating the current atlas for version 1 and 2 profiles. Beds referencing the same
file in one scene share both the CPU atlas and its GPU texture.

A bed can colour its blades differently from its profile: `"palette": "spring-meadow.palette.json"` in the
level (`Bed::palette`, a file beside the level or in `assets/vegetation`). `root`, `middle` and `tip` are sRGB
colours up the clump, `tipStart` is where on its height the tips begin, `blendStrength` how much of the
profile's colour they replace, and `clumpVariation` how far each clump may be lighter or darker. The blades
keep the light and shade of the atlas, compared with its mean (`meanLight`). Only the fragment uniforms differ:
no mesh, texture or draw call. The ground cover, rosettes and flowers keep their colour. A `blendStrength` of
0, or no palette, gives the profile's own look. A copy of the profile with other colours would need its own
11 MB atlas, for its checksum covers both.

## Meadow profiles

A version 5 Grass Patch profile adds six layer switches, material and wind switches,
a bounded height envelope, the GrassMotion response and initial region values.
The four blade groups, the broad-leaf rosette and the flower use independent mip
chains in one array texture. The supplied profiles reference
`assets/vegetation/meadow.rgba8`. Nursery exports include the same bytes inline.
The checksum covers the canonical parameters and decoded bytes in both cases.

A version 2 bed saves the region in local arc and depth coordinates. Each walk and
plane owns its region. An empty outline spans the whole valid walk. The 256-bin
histogram chooses a threshold once, weighted by valid 4 × 4 subsamples. Changing
the seed, target, weights or outline in Foundry requests a new fill. Painting keeps
the threshold fixed. Additive strokes join the tall mask before subtractive strokes
remove samples from both layers. The distance transform runs on the completed union.
The base texture carries ground and tall coverage in R and G, with canopy and root
shading in B and A. A Grass Patch without a region retains its original mask format.

In Game the base and coarse geometry are always available. The renderer prepares
detail geometry before the level pass and may retain cold detail below its memory
threshold. Camera cuts use the coarse mesh until the visible ranges arrive.
The two sides draw in the existing order around the models. The grass shader samples
the level shadow lattice at each root and fades the shadow towards the tip. It uses
the existing 0.60 s history of foot contacts. These transient fields are absent from
the level file and from the atlas.
