# terrainPaint — the terrain painter

Turns a terrain **scene** (`prkos::terrain::scene::Scene`, module `procgen/terrain`) and a **material**
(a `material.jsonc` pack from `assets/materials/terrain/`) into pictures, on the CPU: RGBA8 tiles with
straight alpha, transparent where there is no rock. The engine never paints terrain per frame; tiles are
painted on worker threads once per edit or level load and then drawn as textured quads.

Namespace `prkos::terrain::paint`. No SDL, no window, no global state. It began as the C++ counterpart of
three files of the terrainGen JavaScript prototype, which is no longer used; comments that mention "the
reference" mean that prototype (`procgen/terrain/DETERMINISM.md`, section 1):

| Prototype | Here | Relation |
| --- | --- | --- |
| `src/material.js` | `material.hpp`, `src/material.cpp` | ported exactly, bit for bit |
| `src/materialbake.js` | `material.hpp`, `src/materialBake.cpp` | ported exactly, bit for bit |
| `src/render/gbuffer.js` | `painter.hpp`, `src/painter*.cpp`, `src/raster.hpp` | same steps, own rasteriser |

## Usage

```cpp
using namespace prkos::terrain;

const Description terrain = fromJson(text);
const scene::Scene sceneData = scene::build(terrain);

const paint::Descriptor descriptor = paint::parseDescriptor(materialJsonc);    // throws MaterialError
const paint::Texture detail = paint::bakeDetail(), facets = paint::bakeFacets(); // or the pack's images
const paint::Material material = paint::compile(descriptor, &detail, &facets);

const paint::PreparedScene prepared = paint::prepare(sceneData, &material);    // once per terrain

// on any worker thread: one context per thread, reused for every tile
paint::PaintContext context;
paint::Image tile;
paint::paintTile(prepared, {.worldX = 512, .worldY = 0, .worldWidth = 512, .worldHeight = 512,
                            .pixelsPerUnit = 1}, context, tile);
```

- `prepare` does everything that depends on the scene and the material only (faces, visible wall quads with
  their normals and depth gradients, edges for the relief, colours). The result is immutable and shared;
  the material is referenced, not copied, and must outlive it.
- `paintTile` does everything that depends on the view. It is re-entrant: any number of threads may paint
  tiles of one `PreparedScene` at once. All scratch memory lives in the `PaintContext`.
- A picture does not depend on how the world is cut into tiles (see below), and painting is deterministic.
- `Mode::Material` paints with the material, `Mode::Clay` the bare shading, `Mode::Parts` the kinds of
  the parts in fixed colours (debugging), `Mode::Mask` one mask of the OchreV1 look (below).
- `paintSurface` paints a tile's `Surface` instead of its picture, for a renderer that lights the tile
  itself on the GPU (`prkosEngine/render`, `shaders/terrain.frag`): per pixel the normal (octahedral, 16
  bits), the depth, the value factor (shingles, contact line, the material's value and detail), the
  occlusion, the shadow of the surface's own detail (shingles, tunnel walls), the sky seen through a hole,
  the coverage, and the colour rule's terms (`ColourTerms`: warmth, stain, saturation, tone). `shading`
  gives the scene's constants, among them those of step 4 (`Shading::shadows`): the renderer casts the
  shadows itself, the surface has none. `shadowRay` gives step 4's ray for any light and projection, for
  a renderer that casts shadows where there is no rock. Lit with them the surface gives the picture painted with `TileRequest::shadows` off
  to within the rounding of its terms (`terrain_paint_tests` lights it again on the CPU,
  `engine.render.terrain-shading` on the GPU). The colour rule is split for it: `colour` =
  `finishColour(colourTerms(...), v)`, bit for bit.
- `TileRequest::shadows` off paints without step 4 (the shadows the scene casts) and without its wide
  margin on the side of the light.

## The OchreV1 look

A scene built from a description of the OchreV1 look (`scene::Scene::visual`, version 2; see
`procgen/terrain/visual.hpp`) is painted with the pigment of `ochre.hpp` instead of a material: `prepare`
ignores the material (and keeps the scene's light colours), and per pixel the painter

1. finds the rock's own point (a wall or a floor moved back by the projection of its depth below the front
   face), the distance D of a front face pixel to the edges of its face (the relief's edge distance, measured
   at least 16 units in), and whether it is a walk plate (kinds CAP, CAP_LOW) or the floor of a blind cavity;
2. asks the masks there (`ochre::Look::masks`: exposure, wet, the fine grain, tone, old paint, oxidation,
   peeled coat, the grooves of the layers; all sampled in the level's metres through `visual::WorldFrame`)
   and maps them through the palette (`ochre::Look::albedo`, linear RGB);
3. darkens the albedo inside a blind cavity under its upper rim (up to 30 % over 0.12 m) and lifts it a
   little over its lower rim, adds the plate's tone, and keeps `highlights` of the rim light on the rock;
   inside a peeled patch of the body (`scene::Peel`, on the body's front face only) it shows the lighter warm
   layer under the coat without its old paint, darkens the albedo to 0.78 in a band 0.06 m wide along the
   patch's sharp edge (over the coat's broken edge, 0.02 m, then the layer: a dark line marks the step) and
   lets the opposite edge blend into the coat (`ochre::peelAt`);
4. wears the body's front face where it meets the air (`ochre::ErosionTable`, `src/painterErosion.cpp`):
   on a lattice fixed in the world it finds the nearest air on screen (the rock is the front faces of the
   body, the cap and the talus; openings, galleries and open space are air) by an exact distance transform,
   the rock's thickness across the point and the kind of underside above the air below, and turns them into
   a strength (`ochre::erosionAt`: side 1, oblique and above 0.7, ceiling 0.3, arch 0.4, overhang 0.5, 0 on
   the walk lines of `scene::Scene::walk`, narrow pillars spared); the surface moves by up to 0.12 m with
   noise channel 50, which moves its depth in a `Surface`, darkens its hollows and tilts its normal;
5. lights it once, in linear light (the shading value times the light's colour) and writes sRGB.

The details fade with the camera footprint (`ochre::detailAt` of the tile's own scale, which the renderer
chooses from the camera's: `terrainTileLevel` in `prkos/render/detail.hpp`), never the masses, openings or
edges. A blind cavity stays opaque also when the tunnels have haze. `Mode::Mask` shows the numbers instead
(`TileRequest::mask`: compactness, zones, the classes and depths of the openings, the pigment masks, the
exposure, the erosion), unlit, in a picture as in a `Surface`. A `Surface` of such a scene holds the albedo in
sRGB and the share of the rim light (`Surface::material`, `Shading::ochre`), and `terrain.frag` lights it the
same way. A palette change only recolours: the masks stay the same bytes. Not implemented: a specular term
(`roughness` has no shader term to drive).

Traces where buildings meet the rock (`TileRequest::contact`, a `terrain::contact::Layer`) come last in
the material and first in the shape: a broken edge is a pocket in the depth and the normals of its face, a
heap or a stone is triangles rasterised among the prisms (`painterContact.cpp`), so both are lit, shaded and
shadowed like the rest, with no draw call of their own. Their colours come from the ground they lie on
(`ochre::settled`, `ochre::worn`). Without a layer the tile is the same bytes; `MaskView::Contact` shows the
masks.

## The material

`parseDescriptor` reads `material.jsonc` (comments and trailing commas allowed), fills in the defaults and
names the member in every error. `compile` builds the ramp lookup table, the mip chains and the automatic
colours (`stoneOf`, `harmonize`). `facetNormal` and `colour` are the rule per pixel; what the prototype
keeps in the mutable material between the two calls lives in a `MaterialState` per thread. `bakeDetail` and
`bakeFacets` produce the procedural textures.

All of it is deterministic: `terrain_paint_tests` compares the baked textures, the compiled tables and
161 920 colours exactly with `prkosEngine/tests/fixtures/terrain/paint-reference.json`. When a change of
them is intended, rewrite the fixture with the other terrain fixtures:

```sh
cmake --build --preset release --target update-terrain-fixtures
```

Not ported: `toJSONC` and the comment table of `material.js` (writing a material pack is an editor task).

## The steps of a tile

The steps and their constants are those of `gbuffer.js` (terrainGen `ARCHITECTURE.md`, section 6):

1. **G-buffer** at full resolution: per pixel the face that owns it and its depth; for walls the normal.
   Prisms are drawn far to near: back face, floors of the holes, visible walls, front face.
2. **Relief**: the distance of every front-face pixel to the edges of its own face, which rounds the edges.
3. **Volume** of the rounded masses (blurred mask, three scales), **shingles** (cells along the ribs) and
   **hole depth** (funnels, the light and the haze inside the holes) as low-resolution fields.
4. **Low-resolution depth**, with a 200 unit margin on the side of the light.
5. **Shadows**: one ray per texel towards the light through a min-depth pyramid (blocks of 16 and 4),
   softened 3 x 3.
6. **Ambient occlusion**: depth against its box mean, radius 9 and radius 32.
7. **Shading** per pixel: toon steps, sky ambient and rim, bounce from below, light inside holes, contact
   lines, the tone of the plate; then the colour rule of the material (with drips below top edges).

Inside a closed cave (`scene::CaveLight`, a floor curve's `dark`) the open space and the walls behind it
keep only the sky and the sun its mouths let in: both multiply the occlusion and the sky seen through a
hole, and the missing sun is a shadow. The rock behind the back wall (kind `DEEP`) is painted as a back
wall, darker. All of it goes into the occlusion, the shadow and the hole sky of the `Surface`, so the GPU
lights it the same way without a change of its shader.

## Deliberate deviations from `gbuffer.js`

The prototype draws with Canvas2D and works around its blending. This module has its own scanline
rasteriser, so those workarounds are replaced. Each is marked where it happens in the code.

- **No blending in the G-buffer.** A pixel belongs to the one face that covers its centre and has that
  face's exact depth and normal (the prototype encodes them in 8-bit colours and repairs blended edge
  pixels). Shared edges are evaluated the same way from both sides, so walls are not grown by a fraction
  of a pixel to hide seams.
- **Separate coverage.** The alpha is the coverage of the union of all faces, sampled 8 x 4 times per
  pixel. A covered pixel whose centre lies outside every face takes the face of a direct neighbour. The
  colour of an edge pixel is the full colour of its face: nothing of a background bleeds in. Along almost
  horizontal edges the alpha has 4 levels only.
- **Analytic edge distance.** Relief and hole funnels use the exact distance to the outline (a band per
  edge, a sector at every reflex corner) instead of strokes of decreasing width. The slope of the relief is
  the difference of its profile over one world unit, taken no closer than 1.25 units to the edge: that is
  what the prototype's pixel differences give at 0.906 pixels per unit, the scale its look was tuned at,
  and here it holds at every scale.
- **Fields on world lattices.** The low-resolution targets lie on lattices fixed in the world and have the
  margin their filters need; the small margin of the depth target is 34 units instead of 12, the radius of
  the large occlusion. In the prototype the filters are cut off at the border of the target, differently
  for every view; here a tile equals the same area of a larger picture.
- **Pixel coordinates are snapped** to 2^-20 pixels, so that an edge running exactly through a sample falls
  on the same side in every tile.
- **Masks of the volume and of the holes are not anti-aliased** (they are blurred right afterwards).
- **Shingles** keep the constants of a cell in a small grid per tile instead of hashing them per pixel; the
  values are the same.
- **Haze inside holes** lowers the alpha (straight alpha) unless the request names a colour to fade to.

Tile independence, as tested: at scales that are a power of two a picture painted as tiles must be
identical, byte for byte, to the picture painted in one piece. At other scales the sample positions of two
tiles differ in the last bit, so the test allows 0.05 % of the pixels to differ by up to 3 of 255; the
tilings it paints (scales 0.906 and 3.3) come out identical too.

## Performance

`reference_s37` (1800 x 600 units, 84 prisms), one thread, RelWithDebInfo, measured with
`terrain_paint_probe --repeat 9` on the development machine while other builds were running:

| Tile | Time | Per megapixel | raster | relief | fields | shadow | AO | shade |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 512 x 512 px at 1 px per unit | 49 ms | 188 ms | 4.9 | 0.7 | 8.0 | 13.1 | 1.2 | 21.2 |
| 512 x 512 px at 2 px per unit | 56 ms | 212 ms | 4.9 | 0.5 | 4.2 | 22.3 | 1.4 | 22.1 |

`prepare` takes about 2 ms. Painting scales with the number of threads: 16 threads painting the same tile
at once need about 10 ms per tile (8 cores with two threads each). `terrain_paint_tests` prints these numbers on every run.

The time goes into the colour rule of the material (about 60 % of the shading; it is an exact port and has
not been restructured for speed) and into the shadow rays. A `Surface` casts no shadows and costs a third
less: `terrain_paint_probe ridge_s37.json --surface` paints in 118 ms instead of 182 (shadows 0.3 ms
instead of 51). Zoomed out, the cost per pixel rises: the fields
keep their resolution in world units and the margins stay 200 units wide.

## Files

| File | Content |
| --- | --- |
| `include/.../material.hpp` | descriptor, compiled material, colour rule, baked textures |
| `include/.../painter.hpp` | `prepare`, `PaintContext`, `paintTile`, `paintSurface`, `shading`, `shadowRay` |
| `include/.../ochre.hpp`, `src/ochre.cpp` | the OchreV1 pigment: masks, palette, linear light |
| `src/material.cpp`, `src/materialBake.cpp` | the ports of `material.js` and `materialbake.js` |
| `src/raster.hpp` | polygon and convex scanners, the coverage plane |
| `src/painterScene.hpp`, `src/painterPrepare.cpp` | the prepared scene |
| `src/painterBuffers.hpp`, `src/painterInternal.hpp` | scratch buffers, lattices, the edge distance |
| `src/painterFields.cpp` | rasterising the G-buffer, the volume and hole fields |
| `src/painterErosion.cpp` | OchreV1: the visual erosion's field and the distance to the walk lines |
| `src/painter.cpp` | `paintTile`: relief, shingles, shadows, occlusion, shading |

Tests and tools (in `prkosEngine/tests/terrain`): `terrain_paint_tests` (test `engine.terrain.paint`) checks
the material against its fixture and the painter for determinism, thread safety, tile independence and
alpha; `terrain_ochre_paint_tests` (test `engine.terrain.ochre-paint`) the OchreV1 look: palettes, masks
that do not follow the palette, threads, the seam of two pieces, opaque blind cavities, its surface lit
again, its masks as surfaces and the same openings at every scale; `terrain_ochre_erosion_tests` (test `engine.terrain.ochre-erosion`) its weathering: the peeled patches
from the generator to the picture, and the visual erosion (its rule, 0 on a walk line, narrow pillars
spared, the same bytes in tiles); `terrain_paint_probe` paints a description or a golden case to a PNG
(`--help` lists the options, `--ochre` builds a golden case again in the OchreV1 look).
