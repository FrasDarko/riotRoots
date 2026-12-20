# render

Draws what the generators produced. It knows nothing about level files: it takes immutable geometry
and a camera, and a different game can feed it its own data.

| Header | Gives you |
| --- | --- |
| `prkos/render/painterlyRenderer.hpp` | `prkos::paint::PainterlyRenderer`: draws castings and building envelopes with the registered materials on the SDL GPU device. `Instance` is one thing to draw and `Appearance` sets the level's view and sun or the sky's light (`SkyLight`: a day that passes), the shadows, the lamps (`Lamp`: point lights), the detail, the weathering and the inspection channel; `Backdrop` the rock drawn with them, the daylight inside rooms and caves, and the buildings set into the rock (`BuildingVertex`) with what they take of it. |
| `prkos/render/models.hpp` | `prkos::paint::ModelHandle` and `ModelInstance`: any `prkos::model::Model` (a skinned character, a held item, a prop) uploaded once and drawn every frame among the rooms and rock, lit and shadowed as they are (`PainterlyRenderer::uploadModel`, `draw`, `drawModels`) |
| `prkos/render/painterlyMesh.hpp` | the CPU side of that renderer: meshes and material slots, without SDL |
| `prkos/render/skinLibrary.hpp` | `prkos::paint::SkinLibrary`: editable surface treatments of the architecture, and their PNGs |
| `prkos/render/layerPack.hpp` | `prkos::paint::LayerPack`: clean bases skins paint, the brushwork and older coats of their paint, and the substrates, rust and growth fields that weather them |
| `prkos/render/terrainLayer.hpp` | `prkos::paint::TerrainLayer`: paints a terrain scene (`prkos::terrainPaint`) in tiles on worker threads as its surface, and lists them for `PainterlyRenderer` to light and draw (`Backdrop`) |
| `prkos/render/detail.hpp` | `prkos::paint::Detail`: how many pixels terrain tiles and room surfaces are made with (Full, Half, Quarter), and the resolution of the terrain tiles for a camera |

Depends on: `prkos::architecture`, `prkos::buildings`, `prkos::terrainPaint`, `prkos::model`, `prkos::platform`, SDL3. Target:
`prkos::render`. Every class belongs to the thread that owns the SDL renderer. Background work
(material loading, terrain tiles) runs on threads the objects own and join.

## Example

One frame of a game: the rock first, the structures in front of it, all drawn in one GPU pass so that
the level's light and its lamps light them alike.

```cpp
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/render/terrainLayer.hpp"

prkos::paint::PainterlyRenderer painter(device, renderer, prkos::platform::assetRoot(),
                                       /*backgroundLoading=*/true);
prkos::paint::TerrainLayer terrain(device, prkos::platform::assetRoot());
terrain.show({rock, &rock->scene},            // keeps the LevelTerrain alive while painting
             {.origin = {rock->extent.left, rock->extent.top}});

// every frame
SDL_RenderClear(renderer);
terrain.prepare(camera, viewport);                  // finished tiles; missing ones are requested
prkos::paint::RenderStats stats = painter.draw(scene, camera, viewport, {}, false, {terrain.quads()});
bool finished = !stats.pending && terrain.complete(); // e.g. before taking a screenshot
SDL_RenderPresent(renderer);
```

`scene` is a `std::vector<prkos::paint::Instance>`. `prkos::runtime` builds it from a level (see
`prkosEngine/runtime/README.md`).

The terrain layer paints every tile of the rock as its surface, not as the painter's lit picture
(`prkos::terrain::paint::Surface`: normal, depth and value factor in an RGBA16 texture; occlusion, the
shadow of its own detail, hole sky and coverage; the colour rule's terms) and uploads the three textures to
the GPU device at once, with the terrain's shading constants (`TerrainShading`: the light, the sky, the
holes, the shadow rays, the material's ramp and tints, one uniform block under SDL's 4 KiB). It also paints
the rock as far beyond the view towards the light as the shadow rays reach (200 units, about 8 m, along the
ray), whose shadows fall into the view, and lists the tiles it paints ahead of the view, so that the shadows
the renderer keeps have their depth before they come into view. `PainterlyRenderer::draw` draws the tiles of
`Backdrop::behind` before the rooms and those of `Backdrop::front` (rock the rooms are dug into) after them
and lights them in `shaders/terrain.frag`: the painter's shading and colour rule, so the tile looks as
painted (`engine.render.terrain-shading` compares the two: 99.9 % of the pixels within 3 of 255). Rock of the
OchreV1 look (`Shading::ochre`, `misc.z` 2) carries its albedo in the terms instead, which the shader lights
once in linear light (the same test compares that picture too). `TerrainLayer::setMask` paints one of the
masks of that look instead, for inspection, which the shader shows as it is (`misc.z` 3).

A tile's resolution follows from the camera's pixels per metre (`terrainTileLevel` in `detail.hpp`): at Full
detail each of its pixels covers 0.7 to 1.43 of the screen's, and the painter fades the rock's details by it.

One light, the level's, lights the rock, the rooms and the castings, and the sun's shadows are cast on the
GPU (`Appearance::shadows`) for all of them together, as the painter casts the rock's (its step 4) but on a
lattice at the screen's resolution (at most eight texels per unit; `Appearance::shadowDetail` takes half or
a quarter of that), fixed in the level and reaching as far beyond the view as the rock painted for it. The
lattice keeps what the rock, the rooms and the buildings cast from frame to frame: it casts them again only
where a tile or a room comes or goes or the buildings or what they take of the rock are replaced, where it
comes to lie anew as the view moves (in steps of 128 texels, with as many to spare around the view), or all
over when the light, the resolution or the depths change. `shaders/rockDepth.frag` draws the rock's depth,
`castingDepth.frag` that of the rooms and castings within their parity mask (those up to 8 m beyond the view
on the side of the sun too) and `buildingDepth.frag` that of the buildings set into the rock, the nearest
staying. A room dug into the rock first clears the rock's depth within its mask (`castingCut.frag`): the rock
dug out of it casts no shadows, while the rock laid over its edges (`Backdrop::front`) still does.
`shadowMin.frag` keeps the nearest depth of its 4 x 4 and 16 x 16 blocks (`fullscreen.vert`), so that
`shadowMarch.frag` skips what cannot shadow a ray (the march is `shaders/latticeMarch.glsl`, shared with the
lamps and the models), and `shadowSoften.frag` softens the edges, along the rows and then the columns, as
softly on the screen as the painter at half its resolution; `terrain.frag`, `casting.frag` and
`building.frag` sample them depth-aware (`shadow.glsl`), as the painter does. Without rock the sun's ray is
the one the painter would cast with (`prkos::terrain::paint::shadowRay`). The test above prints what the
shadows cost and checks that they fall where the painter's do, that rooms, buildings and the rock shadow each
other, and that those kept are the ones cast anew after a building came, changed or went.

Lamps (`Appearance::lamps`, at most `maxLamps` a frame: the first that are on and reach the view) are
point lights hanging where they are drawn in the plane characters move in, as if one of them carried
it. They light the rock, the rooms and the castings as the sun does (`shaders/lamp.glsl`):
their light adds to the shading value with the level's diffuse share, by the inverse square of the
distance and fading out at their reach, so the rock answers it along the material's ramp and turns the
light's colour towards its own, and a room's material answers it as it answers the sun. They cast their
shadows on the same lattice: `lampMarch.frag` sends a ray from each texel within a lamp's reach to the
lamp (its depth changing in a straight line on the way), with the sun's skipping and bias, a lamp to a
channel, and `shadowSoften.frag` softens them. A shadow takes as much of a lamp's light as of the sun's.
A lamp a model carries (`Lamp::carrier`) casts no shadow of that model: the hand that holds it does not
darken its light. Four lamps add about 0.25 ms to a 1920 x 1080 view on the development machine's
integrated GPU, and about 20 ms to the game's 1280 x 720 on a GeForce GT 710 (`docs/PERFORMANCE.md`); the
test above checks that a room's roof shadows its rear wall from a lamp above it. A tile painted for `draw`
shows its picture until its replacement is ready.

The sky's light (`Appearance::sky`, `SkyLight`) stands for the level's sun and ambient light when a day
passes: a sun or a moon whose direction lights the rock (each tile's `TerrainShading` is pushed with it
instead of the direction it was painted in), the rooms, the castings, the buildings set into the rock and the models
and casts the shadows,
and whose strengths and colours scale and tint the ambient light and the sun's (`skyLight` and `sunLight`
in `terrain.frag` and `surfaceLight.glsl`); the lamps' light stays as it is. The rock keeps the small
shadows of its own detail as they were painted in the level's sun, and the daylight lets the sun into the
rooms where it let the level's in. Without it the picture is the level's own to the pixel. A light that
turns from frame to frame makes the lattice cast everything again in every frame: about 33 ms of a frame on
a GeForce GT 710 (`docs/PERFORMANCE.md`).

Daylight (`Backdrop::daylight`, `prkos/geometry/daylight.hpp`; for a level `prkos::LevelDaylight`) says how
much of the sky and the sun reaches each point: inside a room only what its openings and windows let in,
in a dark cave the cave's. It is uploaded as an RG texture when it is another field than the last
frame's, and rooms and castings (`casting.frag`) take the ambient light times its sky and the sun (and the
light through a rear window) times its sun, looked up where they lie in the plane of the level: as much
lower as they are drawn higher for lying further back, and a room's `walkFrontM` higher. A face running
back from an upper edge looks a little above itself, so a floor takes its room's light and a roof the
sky's. Lamps are not changed: a closed room is lit by its lamps. The rock is not changed either; the
painter lights it in its caves (`terrain::scene::CaveLight`).

Buildings set into the terrain (`prkos/procgen/buildings`: `Backdrop::buildings`, their triangles as
`extrude` orders them, and `Backdrop::cut`, what they take of the rock as
`buildings::cutField` samples it) are drawn against the rock in depth. The field is uploaded as one
four-float texture when it is another object than the last frame's, and every shader that draws the rock
looks it up (`shaders/terrainCut.glsl`): a point of the rock is mapped to where a building at its depth
would be drawn (a building lies `walkFrontM` lower and rises with depth, as the rock does), and where it
lies in what a building takes, less deep than that part reaches, `terrain.frag` does not draw it and
`rockDepth.frag` casts no shadow with it. The rock behind the building stays. After the rooms and castings
the buildings get a pass of their own: `rockCut.frag` (rockDepth.frag compiled with `BUILDINGS`) writes the
depth of the rock left, then `building.vert` and `building.frag` draw the triangles in their order where they
lie in front of it, so the rock covers what of them is buried in it. At the edge of the envelope lies the
contact (`CutPart::contactM`): looked up where the building's front is drawn, it is drawn in front of the
building there, so that the rock covers the outer edge of the shell; all of it where the rock's face lies at
the building's front, less of it the further back the face lies, none from `contactReachM` (0.75 m) back,
where the building honestly stands out of a recessed face. The terrain the tiles were painted from is not
changed, so moving a building gives the rock back at once. Buildings the rock covers
(`Backdrop::buildingsBehind`) are drawn before it, without shadows. Without a GPU device the caller draws
the buildings itself.

Their material (`Backdrop::buildingMaterial`, `shaders/buildingMaterial.glsl`) is worked out per pixel where
the surface lies before the projection: the projection is affine, so undoing it at the vertices is exact
between them, and nothing is stored or sampled by wall, floor or texture coordinates. Its pigment is
`buildings::pigmentShares` in GLSL, every number of it from `buildings::pigmentField`; change both together
(`engine.render.terrain-shading` compares them pixel by pixel in every palette). The colours are mixed in
linear light. Its fine surface is one repeating tile (`assets/materials/ceramic`, `src/ceramicTile.hpp`) laid
on square to the three axes and weighted by the normal. The tile holds the slopes of its height, not normals:
along an axis's projection they are components of the gradient in space, so the three add up without tangent
frames, a level tile leaves the geometry's normal exactly as it is, and mipmaps average slopes. The relief
turns only the normal the light takes, never the depth, the outline or the shadows. The relief of the skin,
large cells with cracks along their borders and zones of fine crackle, is `buildings::reliefAt` in GLSL
(`shaders/buildingSkin.frag`; the same test holds the two together). Its search for the nearest borders is
too dear for every pixel of every frame, so it is kept: the level's view only ever moves over the buildings
as they are drawn, and their slopes are drawn once into texels of a grid fixed in the level
(`PainterlyRenderer::Impl::Skin`), at the screen's resolution or up to half an octave finer, with the mean
over a texel, so that cracks narrower than one fade instead of flickering. As the view moves only the strip
that comes into it is drawn; a change of the buildings, the material or the zoom's half octave draws the view
anew. `building.frag` looks the slopes up and adds them to the tile's. Wear (chips, and fine
scratches) takes the layered pack's growth fields, more outside, on tops and along front edges, in patches.
The frames and ribs of windows are the same ceramic left clean (`MeshVertex::clean`): the palette's main
colour alone, about a quarter of the fine relief (`buildings::cleanRelief`) and none of the skin, the wear or
the minerals. The groove round a frame is not in the mesh: `MeshVertex::groove` says how far across it a pixel
lies, and `grooveSlope` bends the normal there by the mean slope over the pixel, so it fades from afar.
A change of the material uploads nothing. In Foundry `--focus x y width --channel albedo` captures the colour
without light, `uv` slanting bands cut through space, which break where a surface's place does, and `normal`
the normal the light takes.

Buildings cast shadows as the rooms do: their triangles go into the shadow lattice, where they are solid
behind their nearest depth, so a roof shades the inside behind it, a slab what hangs under it, and all of
them the rock, the rooms and the models, from the sun and from the lamps. They lie in the sun's shadows as
well: `building.frag` lights the material with the ambient and the sun's part
(`buildings::ambientLight`, `directLight`), takes a shadow's share of the latter (`TerrainShading::light`)
and of both what does not get into a hollow (`buildings::openness`, in the vertex). In the contact the lattice keeps the rock, as the
picture does: the rock over the shell's edge takes the shadow of where it lies. The lamps light them with the
code the rock and the rooms use (`lamp.glsl`), by the material's normal, in the lamps' shadows. A lamp
adds as much, against a face turned to the viewer in full sun, as on a room.

What the buildings leave where they meet the rock (`prkos/procgen/terrainContact`) needs no pass and no
shader of its own. On the rock it is painted into the tiles: `TerrainLayer::show` takes the layer, and when
only the layer changes, only the tiles that touch changed blocks are painted again, the old ones staying
until then. On the buildings each vertex holds how much minerals and sediment lie there
(`buildingVertices.hpp`: `buildingVertices(mesh, shell)`), and the shader mixes them into the material in the
rock's colours (`Backdrop::settling`, `terrain::paint::ochre::settling`). The rock's material has one roughness for all rock, so the traces
do not change it.

Rooms are drawn in the level's oblique projection (`prkos::Perspective`, `Appearance::perspective`):
a point `d` metres further back is drawn `rise × d` higher (tan 10°, about 0.18, by default), as the rock is. A
room's front lies `walkFrontM` (a third of a metre on screen) in front of the gameplay plane, as the
front of the rock's walkable plates does, so a room is drawn that much lower than its gameplay
outline and a character stands as deep on a floor as on the rock. Each vertex carries how far behind
the room's front it lies (`Vertex::depth`, metres), and the front stands as deep as the rock's walkable
plates (`TerrainPlacement::frontZ`, `prkos::LevelTerrain::frontZ`), so that rooms and rock meet in one
depth for the sun's shadows. Another perspective rebuilds the room meshes. Rooms are lit by the light
the rock is painted with: its sun (`sunlight`), its ambient light, the sun's and how much of it a shadow
takes (`TerrainShading::light`; without rock the terrain's defaults, `defaultLevelLight`). A room takes
the rock's shading value in linear light, so that a face turned to the viewer in full sun shows its
material's own colour, lifted as the rock's ramp lifts a shadow (`rampLift`): the same light, and the
same shadow, look alike on both. Paint keeps its colour in shadow, as a painter keeps it: a shadow takes
less of a room's colour than of its brightness (its chroma falls as the square root of the brightness),
and light above white is compressed, keeping its hue, instead of clipped (`engine.render.terrain-shading`
checks that a shadow is as deep on a room as on the rock and leaves more of its colour). Each exposed upper edge of a room
(`RoomPiece::tops`) becomes a face running back, lit as a horizontal surface, with the skin role
`deck` inside a room and `roof` outside; these faces are drawn before every front face, from the
lowest up. The rear wall and its window are raised to the room's depth and cut off under the roof
profile, keeping their material in place; below its sill it is a wainscot, with a thin profile in
the role `seam` along the line between the two. The rear plane is drawn a little less saturated
and cooler than the gameplay plane, as if seen through air. The front of a slab is drawn in layers
parted by a dark groove (`seam`): a floor's deck plate (`floor`) over its beam (`structural`), a
roof's thin cladding (`roof`, as the face running back from it) over the beam that carries it
(`ceiling`). The structure is bolted together where it meets: a plate (`joint-splice`) across
each load-bearing wall below its haunch, a long one (`joint-splice-long`) across a wide wall, on a
floor's beam near the walls it spans between and about every four metres, and high on each frame
rib, a tall one (`joint-splice-tall`) along a slender rib, which stands in a shoe (`joint-cap`) on its
sill. Each plate differs a little in size and place from the next. A wall's edges, and a frame
member's, are turned in one continuous band, mitred at corners and following its
haunches. A fillet between two rooms is finished as the slab it grows from, as a roof where it is
open to the sky. The solid structure has a light rim along its outline (vertices marked with a blend
below -29.5 are drawn as light only, whose tangent carries the edge's outward normal so that only
edges facing the level's sun catch it; it fades where the sun's shadow falls), and a rib is lightened by round holes
through which the rear wall shows. A recessed opening shows the wall's thickness in its shaded
jamb (`recess`); window glass carries diagonal reflections and grime towards its sill. A prop's rear row (`RoomPiece::rearRowM`) is drawn
before anything else of its room, raised to its depth, cut off under the floor and between the
walls, and shaded darker and flatter as a frame member behind the gameplay plane is. A room is
drawn after the rooms it stands on (`appendArchitecture`), so what stands on a roof covers the
face running back from it. Through a doorway the rear plane shows the doorway's floor running back
and the wall past it, in the skin role `recess`. `facadeBounds` gives a building's bounds as
drawn.

## Models

`uploadModel` puts a `prkos::model::Model` on the GPU once: its vertices (position, normal, tangent, texture
coordinates, four joints and weights) and triangles in two buffers, its images decoded as the rest of the
renderer decodes PNGs, with mipmaps (base colour and emission in sRGB), and a material constant block per
part. A model has at most `maxModelJoints` (85) joints, so that a draw takes its whole palette (3 x 4
matrices) as one uniform push under SDL's 4 KiB; a rigid model is the one-joint case. Each frame `draw`
takes `ModelInstance`s: the handle, the origin on the gameplay plane, how far behind it, the palette and a
tint. Nothing is allocated or uploaded for them but uniforms; `releaseModel` frees the GPU resources.

`shaders/model.vert` skins each vertex (linear blend) and places it as the rooms are placed: a point `dz`
metres behind the gameplay plane is drawn at `(x, y - rise × dz)` and lies at depth `lampDepth + dz ×
unitsPerMetre`, the depth the rooms and the rock use for the shadows (the gameplay plane is
`Perspective::gameplayDepthM` behind the rock's front). `shaders/model.frag` lights the model with the same
code as `casting.frag`, shared through `shaders/surfaceLight.glsl` (the `Sun` block, daylight, the diffuse
and specular light, the paint's colour in shadow), in the shadows `model.vert` finds for each vertex: base
colour, normal map, roughness and metal, occlusion and emission, and alpha masked or blended as the
material says. Daylight is looked up where the fragment lies in the level's plane, as for rooms.

The models are drawn after everything else of the level, the rock laid over the rooms
(`Backdrop::front`) included, as the earthworks ask for the characters: a character walks in front of the
rooms and rock that bound the plane it walks in. They are drawn in one more pass over the level's picture,
with a depth buffer of their own, so that models in front of others hide them and a model's own limbs
are sorted (opaque parts first, blended ones after).

Their shadows are an approximation, found where they fall instead of drawn into the lattice: a figure is
thin and moves by less than a texel from frame to frame, and the shadow of every polygon it has, cast on
the lattice, flickered at its fingers, hair and edges. `ModelPass::upload` fits a capsule round the
vertices each joint moves most (along the direction they spread most in, as thick as their root mean
square distance from it), keeps the 32 largest and drops those thinner than a sixth of the thickest (a
figure's fingers): the batter has 25, her bat one. Each frame `ModelPass::capsules` moves them by their
joints' matrices, for at most 16 models and 96 capsules (`shaders/capsules.glsl`, a uniform block under
SDL's 4 KiB). A capsule's shadow is found analytically for any point and any light: where the ray towards
the light passes nearest to the capsule's segment, it takes all of the light within the capsule and less
over a soft edge as wide as the lattice's softening where it leaves the capsule, and three centimetres
wider per metre on. `modelShadow.frag` lays them over the shadow the rock and the rooms cast, into a copy
of it over the view (only where the boxes round the models can shadow, swept away from the sun as far as
its rays go, are the capsules looked at), and `lampModelShadow.frag` over the lamps'; the rock and the
rooms are drawn in those. A model takes the other models' shadows from their capsules too (not its own: a
face turned from the light gets none of it anyway). What the rock and the rooms cast on a model is found
at both ends of each of its capsules (`modelSamples.frag`): an end takes what the lattice holds where its
ray, followed on away from the light, comes to lie behind the rock (it is the same ray, so softened as the
lattice is), or where that leaves the lattice first, whether the ray towards the light meets anything.
`model.vert` spreads them over the model along each capsule, mixed by how near each lies. On a GeForce
GT 710 the game's demo (1280 x 720) draws a frame in about 9 ms with the models' shadows and 7 ms without
them; drawn into the lattice they took it to about 14.5 ms.

`drawModels` draws models alone in a `PlainLight` (a sun, an ambient light, lamps; no rock, rooms,
shadows or daylight), through the same pipelines and shaders: a tool's test course or an inventory.

Two batters (25 000 triangles, 55 joints and a bat each) add about 0.03 ms of encoding and 0.25 ms of GPU
time to a 1920 x 1080 frame on the development machine's integrated GPU; with no model a frame is drawn
as before, to the byte. `engine.render.models` (`prkosEngine/tests/modelProbe.cpp`) checks both and
compares her pictures in a level and in plain light with `prkosEngine/tests/golden/render.models.txt`; the
same program draws her in named poses anywhere in a level as PNG pictures, and measures the cost.

## Skins

A skin (`assets/materials/skins/*.json`, `prkos/render/skinLibrary.hpp`) finishes the pieces of a
building by role: `structural`, `wall`, `rear` (the rear wall above its sill), `wainscot` (below
it), `floor`, `ceiling`, `edge`, `trim`, `frame`, `glass`, `seam`, `detail`, `deck`, `roof`,
`recess`, `splice` (plates bolted over joints), `splice-long` and `splice-tall` (the long and tall
plates) and `cap` (shoes at the ends of members). A role tints, scales, rotates and weathers the
built-in material, finishes it with a base of the layered pack, or names a base material and brings
its own maps (`roughness` multiplies the registered roughness, so one image set can be glossy in one
role and dull in another).

A layered base (`prkos/render/layerPack.hpp`) is a clean surface, painted, stained, damaged and
corroded in the shader:

```json
"wall": {
  "material": "cast-steel",
  "base": "sheet-welded-a",
  "paint": "#D2553F",
  "coats": ["#8EC0D4", "#EBDDBF", "#3E9A93"], "peel": 0.4,
  "stains": 0.25, "damage": 0.08, "corrosion": 0.1
}
```

`paint` colours a paintable base (its neutral paint is sRGB 178); a natural one, as steel strips or
glass, takes a `tint` instead. Each amount is the fraction of the surface the layer covers, from 0 to
1, and features grow from where they start as it rises instead of fading in. The paint is brushed on
in strokes (the base names its brushwork: along a sheet, down a board, in dabs on tiles and plaster)
and covers older `coats` of other colours, outermost first, which show where it has flaked off
(`peel`): in irregular patches that start along joints, the deeper coats inside or beside the
shallower ones, each with strokes of its own and a small step at the paint's edge. A room takes one of
the pack's three old-coat fields (`coatField`), so neighbouring rooms flake differently. Stains (in
`stainColour`, what a fully stained white surface would look like) soak into the paint and settle
in joints and hollows. Damage chips and scratches through it, more along the joints between tiles,
boards and sheets (found in the base's `id` map) and on some of them than others, first to the
base's outer substrate (primer, cement, brick, raw wood) and then to its inner one (bare steel); the
paint's broken edge catches the light. Corrosion rusts bare steel, and damaged paint over steel as it
advances. Substrates, rust and the growth fields that place each layer are shared by every room and
uploaded once as texture arrays, as are the old-coat fields and the brushwork. Where a field's texels are
larger than the screen's pixels it is sampled as a cubic B-spline, so that the edges of the shapes it
places stay smooth, and every edge fades over about a pixel. The view's
`Appearance::weathering` scales every skin's amounts, peel included (`weathered`): 0.5 shows them as
the skin gives them.

A role's own maps are registered like this:

```json
"detail": {
  "material": "rivet-head",
  "maps": {"albedo": "seed-and-sprocket-v2/sprite/rivet-brass-a.albedo.png", "height": "…"},
  "masterPx": [64, 64]
}
```

`sizeM` is the physical size the maps were painted at and `reliefM` the depth their height map
spans. The base material gives the rest: how the maps repeat (use `cast-steel`, which repeats both
ways, for any surface or strip), and for a fitting such as `rivet-head` the rectangle it is drawn
on: a fitting's maps keep its size and replace only that fitting, not another one in the same role.
A skin without `wainscot` finishes it as `rear`. Material coordinates are world metres, so rooms
side by side continue one pattern whatever size it was painted at; the face running back from an
edge measures U along that edge, so a steep roof is not stretched.

A role may list up to eight finishes instead of one. The n-th entries of all roles form scheme n
(a role with fewer entries repeats them), and each room keeps one scheme, chosen by its identity
(`Instance::variation`, set from the room's owner by `prepareLevelScene`). Rooms of one building
then differ in colour while sharing a palette. Each room and role also starts its repeating images
at a place of its own (`patternShift`; profiles shift only along their length, fittings never), and
each piece of a room is a few percent lighter or darker than its neighbours (`panelTone`). The
height of the wainscot differs from room to room as well.

The palettes `seed-and-sprocket-a` to `seed-and-sprocket-e` finish rooms with the layered pack in
`assets/materials/seed-and-sprocket-v3` and the hardware sprites in `assets/materials/seed-and-sprocket-v2` (their
`README.md` and `manifest.json` describe every map). Sheets, cast panels and boards are 5.12 m wide,
so a pattern repeats rarely; surfaces are stored at 100 texels per metre and the shared layers take
about 6 MB. Only the definitions are read at startup. A role's maps are
decoded on a worker when a visible room first uses them; until then the room shows the base
material. They are loaded at no more than 256 texels per metre at `Detail::Full` (the default), 128 at
Half and 64 at Quarter (finer maps are halved), and sets no visible room uses are released beyond
256 MiB. The terrain's tiles follow the same detail: about the screen's resolution at Full (up to 8
pixels per unit, 192 per metre), half of it at Half. The works hall and its neighbours in the showcase take about 67 MB of textures at Full and Half (the
layered pack is drawn at 100 texels per metre, which Half does not reduce) and 44 MB at Quarter.

## Performance

Nothing is generated in `draw`. Meshes are built once per immutable instance and reused while the
instance is shared. Terrain tiles are painted once per zoom level (about 10 ms for 512² on 16
threads, 48 ms on one) and kept as textures within a memory budget. See `docs/PERFORMANCE.md`.
