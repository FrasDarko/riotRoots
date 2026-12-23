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
   the floor of peeled rock, the grooves of the layers; all sampled in the level's metres through `visual::WorldFrame`)
   and maps them through the palette (`ochre::Look::albedo`, linear RGB);
3. darkens the albedo inside a blind cavity under its upper rim (up to 30 % over 0.12 m) and lifts it a
   little over its lower rim, adds the plate's tone, and keeps `highlights` of the rim light on the rock;
   where the outer layer of the rock has broken away (`peel.hpp`, see below) the coats go with it and the rock
   under it shows in colours of its own (`ochre::PeelColours`), a little lighter on some of the broken edge;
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
the material and first in the shape. Two small buffers are filled before the pixels
(`painterContact.cpp`): where a face is gone (`contact::Gone`), and the nearest loose triangle. A pixel of a
face that is gone takes its depth and normal from the piece or the hollow behind it but keeps the pigment of
the face, so the layers of the rock run on through the rubble; a piece never shows where its face is whole, so
the pieces end at the outline of the rock by themselves. A heap or a stone covers whatever lies behind it, in
the colour of the rock it came from (`ochre::looseAlbedo`). All of it is lit, shaded and shadowed like the
rest, with no draw call of its own. Without a layer the tile is the same bytes; `MaskView::Contact` shows the
masks. Where rock has also peeled, its floor replaces the fine relief of the traces instead of adding to it;
rock laid open only now has neither weathered nor peeled.

### Rock bedding

The body and the back walls share the primary boundaries of `visual::Bedding`. In `src/ochre.cpp`
each bed's seed and index set its number of laminae. Their spacing stretches with the bed so the lines
stay continuous across a change of thickness. A small dip into depth carries the seams onto the walls
of openings. The undercut darkens the joint and the lower lip tilts its normal towards the light.
The grain, mineral flecks and pigment use the same coordinates. The back walls show less contrast.
Fallen blocks keep the surrounding rock's colours but have their own tilt and spacing. The ground
strip keeps its original material and continuous bedding across pieces. Only the main fractures and
their bevels carry over from the caps. The blue channel of `--mode mask --mask exposure` shows the
grooves without lighting.

### Walk plates

For a quick PNG from the repository root, build only the paint probe in a configured build directory.
The first render uses a fixed view of `reference_s37` and writes `build/plates.png`. Change any of the
arguments and run the executable again for the next picture.

```sh
cmake --build build/preview --target terrain_paint_probe
build/preview/bin/terrain_paint_probe --plates
build/preview/bin/terrain_paint_probe --plates --view 1240 128 285 110 --scale 6 --strength 0 --out build/plain.png
build/preview/bin/terrain_paint_probe --plates --view 1240 128 285 110 --scale 6 --out build/detail.png
build/preview/bin/terrain_paint_probe --plates --moisture 1 --out build/wet.png
build/preview/bin/terrain_paint_probe --plates --microcracks 0 --out build/no-fine-cracks.png
build/preview/bin/terrain_paint_probe --plates --peel 0 --wall-microcracks 0 --out build/plain-wall.png
build/preview/bin/terrain_paint_probe --plates --moisture 1 --mode mask --mask moisture --out build/moisture.png
```

`PlateDetail` sets the maximum bed count (4), mean joint spacing (35 terrain units), probability of
continuing across each boundary (0.30) and strength (1). Thin and lower plates carry fewer beds.
`--plate-seed` (default 18) changes the detail independently of the terrain. Use `--light` or `--palette`
to see the same fractures under a different light or in another stone.

`src/plateDetail.cpp` unfolds the top and front of each OchreV1 cap at their common lip. A fracture
starts there and runs both ways. At a bedding plane it usually stops or turns along it. A deeper break
narrows and changes direction. Lower beds have additional joints of their own. The painter caches the
paths in strips along the plate and samples only nearby segments. Each sediment boundary has a narrow
undercut and a ledge that catches the light. Mineral patches follow the two edges of each seam and
the nearest fracture segment. Each segment records its bed so a stain stops where the fracture ends.
The front outline defines the bevels at the ends and the underside. A short contact shadow follows
the visible lip onto the lower course across tile boundaries.
The same normal, value and mineral tint feed the picture and GPU surface. The paint pass leaves the
outline, walk lines and collision unchanged.

`--microcracks` sets the strength of fine fractures on walk plates (0 to 1, default 1).
The ground strip has its own `PlateDetail::groundMicrocracks` setting, off by default. The building material's
warped Voronoi borders are sampled in two dimensions on the unfolded stone. Clusters gather near
larger fractures. They wrap over the lip and stretch along the grain on the front. Each bed has its
own pattern. The narrow grooves tilt the normal, expose flecks of the underlying stone and fade as
the pixel footprint grows. Setting the strength to zero leaves the main fractures intact.

### Microcracks on upright rock

`--wall-microcracks` or `TileRequest::wallMicrocracks` sets the strength of the fine fractures
on exposed rock faces (0 to 1, default 1). The walls share the warped Voronoi borders and narrow
groove profile of the walk plates. Each bed has its own seed. Short cells follow the grain and
gather in softer stone beside joints. The main seams and the floors of deep breaks stay clear.
The fractures alter the normal and pigment before the moisture pass. Use `--peel 0` to turn off
the separate, larger breaks in a preview, or set `peel` to 0 in a level's terrain look.

### Moisture

`src/moisture.cpp` finds outlets under ledges and along bed boundaries on the body and gallery
walls. Each run follows gravity, spreads along exposed seams and spills from a low point. Short
branches start on the wet edge. Runs end at an opening or taper off as they dry.

The painter traces these paths once in level metres and indexes their tapered segments in a
sparse grid. The wet film and the outer contour use separate widths. Taking the union before
shading keeps the drying line off interior joins. Shelter changes the background tone. There
is no capillary rise or transport through microcracks. The walk plates and ground strip stay dry.

Rock is dry by default. Set `--moisture` in the probe or pass `moistureStrength` to `prepare` to
enable the effect (0 to 1). At zero the painter skips both tracing and shading the water.
`--mode mask --mask moisture` shows damp stone in red, flowing water in green and the outline of
older stains in blue. The mask and the lit view share the same field and strength.

### Peeled rock

`peel.hpp` decides once per terrain where the outer layer of the rock has broken away (`VisualParamsV2::peel`,
how often; 0: never) and `prepare` keeps the outlines (`peel::Field`):

1. one candidate per cell and class of size (crumbling 3 to 15 cm, local 15 to 60 cm, delamination 0.6 to
   2.5 m) on lattices of the level's world, with seeds of their own; kept by a chance that rises near the edges
   of plates, cracks (the joints of the drawn shingles), openings and layer boundaries, in soft rock and in
   loose clusters;
2. every kept one becomes an irregular shape along the layers with smaller breaks at its rim, sometimes an
   island of whole rock in it and crumbs beside it; overlapping shapes are traced as one patch with one depth
   (2 to 40 mm), so no edge arises inside;
3. around every outline 30 % of the edge lifts before it breaks, 40 % breaks sharply and 30 % fades out.

The body's front and the plates on it are one surface, the back wall of the galleries another; a patch that
reaches over the edge of its surface is cut off there without an edge. This field skips walk plates,
cavities and buildings. At each pixel, `peel::reliefAt` uses the signed distance to the outline to find
the height and slopes. They change the normal and material while preserving depth, outline and collision.
The light shapes the edge. Edges narrower than a pixel and a half are drawn
that wide with a lower slope; patches narrower than a pixel fade out. The outlines depend on neither palette,
light, zoom nor tile, and `prepare(scene, material, previous)` takes them over from the previous scene when only
those have changed. `peel::GAIN` is set so that 3 to 6 % of the rock is bare at the default amount (4.5 % over
the seeds 0 to 19 of the test world). The views `PeelKind`, `PeelDistance`, `PeelHeight`, `Normal` and `Albedo`
of `Mode::Mask` show the steps, `Mode::Clay` the relief alone.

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
| `peel.hpp`, `src/peel.cpp` | OchreV1: where rock has peeled, the outlines, the profile of an edge |
| `src/painterPeel.cpp` | OchreV1: the surfaces it grows on, the patch every pixel lies in or beside |
| `src/painterErosion.cpp` | OchreV1: the visual erosion's field and the distance to the walk lines |
| `src/painter.cpp` | `paintTile`: relief, shingles, shadows, occlusion, shading |

Tests and tools (in `prkosEngine/tests/terrain`): `terrain_paint_tests` (test `engine.terrain.paint`) checks
the material against its fixture and the painter for determinism, thread safety, tile independence and
alpha; `terrain_ochre_paint_tests` (test `engine.terrain.ochre-paint`) the OchreV1 look: palettes, masks
that do not follow the palette, threads, the seam of two pieces, opaque blind cavities, its surface lit
again, its masks as surfaces and the same openings at every scale; `terrain_ochre_erosion_tests` (test
`engine.terrain.ochre-erosion`) the visual erosion (its rule, 0 on a walk line, narrow pillars spared, the same
bytes in tiles); `terrain_ochre_peel_tests` (test `engine.terrain.ochre-peel`) the peeled rock (its profile, how
much is bare, what a light, a palette, a seed and the tiles change); `terrain_paint_probe` paints a description or a golden case to a PNG
(`--help` lists the options, `--ochre` builds a golden case again in the OchreV1 look).
