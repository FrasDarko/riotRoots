# render

Draws what the generators produced. It knows nothing about level files: it takes immutable geometry
and a camera, and a different game can feed it its own data.

| Header | Gives you |
| --- | --- |
| `prkos/render/atmosphere.hpp` | `render::Atmosphere` prepares shared masks, combines effect pools and provides premultiplied layers and a cached contour mask to `paint::Backdrop::atmosphere`. The painter clips the rear image once at viewport resolution before blending any Front effects. The instance belongs to one world. |
| `prkos/render/painterlyRenderer.hpp` | `prkos::paint::PainterlyRenderer`: draws a level on the SDL GPU device. `Backdrop` is what it draws: the rock, the daylight in its caves, and the buildings set into it (`BuildingVertex`) with what they take of it. `Appearance` sets the level's view and sun or the sky's light (`SkyLight`: a day that passes), the shadows, the lamps (`Lamp`: point lights) and the inspection channel (`View`). |
| `prkos/render/field.hpp` | `prkos::paint::FieldRenderer` draws a vegetation field into a transparent SDL texture. Use `mossOverlay` with `soil` off to tint existing rock. Upload the immutable geometry, instances and R8 moss mask once per edit. Each frame submits contiguous visible ranges and per-plane uniforms. |
| `prkos/render/plant.hpp` | `prkos::paint::PlantPreview` draws a static flower mesh into a transparent SDL texture using four animated joints. |
| `prkos/render/models.hpp` | `prkos::paint::ModelHandle` and `ModelInstance`: any `prkos::model::Model` (a skinned character, a held item, a prop) uploaded once and drawn every frame among the buildings and rock, lit and shadowed as they are (`PainterlyRenderer::uploadModel`, `draw`, `drawModels`) |
| `prkos/render/buildingVertices.hpp` | `prkos::paint::buildingVertices`: the mesh of the buildings as `Backdrop` takes it, with what has settled on them |
| `prkos/render/surfaceLines.hpp` | `prkos::paint::LineSpan`: up to 128 points of a line that lies on the buildings, as `Backdrop::lines` takes it; hidden by the buildings as they hide each other |
| `prkos/render/terrainLayer.hpp` | `prkos::paint::TerrainLayer`: paints a terrain scene (`prkos::terrainPaint`) in tiles on worker threads as its surface, and lists them for `PainterlyRenderer` to light and draw (`Backdrop`) |
| `prkos/render/aetherGpu.hpp` | `prkos::render::AetherGpu`: Aether's frame on the GPU, the passes of `prkos::aether::planGpu` with the GLSL of `prkosEngine/aether/shaders`, from the inputs the CPU reference takes, read back into its types, each pass timed by its fence; `stepMedium` for one step of the medium (`mediumStep.comp`) from a CPU `Medium`'s state; `createAetherDevice` for a device of its own without a window |
| `prkos/render/detail.hpp` | `prkos::paint::Detail`: how many pixels terrain tiles and shadows are made with (Full, Half, Quarter), and the resolution of the terrain tiles for a camera |

Depends on: `prkos::vegetation`, `prkos::sokrat`, `prkos::buildings`, `prkos::terrainContact`, `prkos::terrainPaint`, `prkos::model`, `prkos::aether`, SDL3. Target:
`prkos::render`. Every class belongs to the thread that owns the SDL renderer. Background work
(terrain tiles) runs on threads the objects own and join.

## Example

One frame of a game: the rock, the buildings set into it and the models among them, lit alike by the
level's light and its lamps.

```cpp
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/render/terrainLayer.hpp"

prkos::paint::PainterlyRenderer painter(device, renderer, prkos::platform::assetRoot());
prkos::paint::TerrainLayer terrain(device, prkos::platform::assetRoot());
terrain.show({rock, &rock->scene},            // keeps the LevelTerrain alive while painting
             {.origin = {rock->extent.left, rock->extent.top}});

// every frame
SDL_RenderClear(renderer);
terrain.prepare(camera, viewport);                  // finished tiles; missing ones are requested
prkos::paint::Backdrop level{.rock = terrain.quads()};
buildings.show(level);                              // prkos::paint::BuildingScene
painter.draw(camera, viewport, {}, false, level, models);
bool finished = terrain.complete();                 // e.g. before taking a screenshot
SDL_RenderPresent(renderer);
```

`prkos::runtime` prepares the buildings of a level (see `prkosEngine/runtime/README.md`).

The terrain layer paints every tile of the rock as its surface, not as the painter's lit picture
(`prkos::terrain::paint::Surface`: normal, depth and value factor in an RGBA16 texture; occlusion, the
shadow of its own detail, hole sky and coverage; the colour rule's terms) and uploads the three textures to
the GPU device at once, with the terrain's shading constants (`TerrainShading`: the light, the sky, the
holes, the shadow rays, the material's ramp and tints, one uniform block under SDL's 4 KiB). It also paints
the rock as far beyond the view towards the light as the shadow rays reach (200 units, about 8 m, along the
ray), whose shadows fall into the view. What a view needs is listed by `src/terrainDemand.hpp`: the tiles it
holds and will hold as it moves on, those that can shadow it, and those round it; `sokrat::planWork` puts
them in the order they are painted in, by when each is needed, and leaves out what the view would have left
before it is ready. Tiles beyond the view are listed too, so that the shadows the renderer keeps have their
depth before they come into view. `TextureStore` (`src/gpuResources.hpp`) fills the textures of released tiles
again (`TerrainQuad::upload` tells what they hold). `PainterlyRenderer::draw` draws the tiles of
`Backdrop::rock` and lights them in `shaders/terrain.frag`: the painter's shading and colour rule, so the tile looks as
painted (`engine.render.terrain-shading` compares the two: 99.9 % of the pixels within 3 of 255). Rock of the
OchreV1 look (`Shading::ochre`, `misc.z` 2) carries its albedo in the terms instead, which the shader lights
once in linear light (the same test compares that picture too). `TerrainLayer::setMask` paints one of the
masks of that look instead, for inspection, which the shader shows as it is (`misc.z` 3).

`TerrainLayer::prepare` also takes the places the view may go to next (`TerrainInterest`: the camera as it would
be there, and how soon): another character's, or where the camera is on its way to. `alsoWishes` adds what they
need to the view's own list, each tile once, with the earlier time and the more important use of the two, so that
a tile two views need is painted once and stays while either needs it. Beyond the 0.6 s the view itself is
foreseen they come after all its own tiles and share `TerrainPolicy::elsewhereBytes`, as far as the view leaves
it; nearer than that they count as its own. `TerrainLayerStats::elsewhere` and `elsewhereReady` say how far they
are. Without any, as in an editor, nothing changes.

A view whose way is known, as while the game's camera travels, is prepared along it instead of by its speed: give
`prepare` its cameras at some times to come (`TerrainWaypoint`), and each tile is needed when the view first
shows it on that way, at the resolution the view has there.

A tile that is not ready when the view needs it is late, and `TerrainLayer::quads` lists for its place what
there is: tiles of another resolution held from before, tiles of the terrain before its last change (an
editor's default, `TerrainPolicy::showEarlier`) and, with `TerrainPolicy::resident`, the whole terrain painted
at one coarse level and never released. They are cut to whole cells of the grid all resolutions share
(`TerrainQuad::part`), so no place is drawn twice, and cast no shadow (`casts`); the last complete view's tiles
go on casting theirs without being drawn (`drawn`). `TerrainLayerStats::coverage` says what the view is made
of, and `TerrainLayer::pace` how long tiles wait and take.

What the tiles take is bounded twice. `TerrainPolicy::textureBytes` is a budget: above it the longest unseen are
released, but a view that needs more gets more. `TerrainPolicy::mostBytes` is a limit (an editor has none): a
tile is painted only when there is a place for it besides all that is held and on its way. To make one, tiles
without a use go first, then those for views elsewhere, then those only foreseen, then an earlier view's, and
these only where the resident rock stands in. A view whose own tiles do not fit takes them a level coarser, now
and ahead (`TerrainLayerStats::coarser`), and goes back once a fifth of the limit would stay free. A GPU that
refuses a texture lowers the limit to what it had room for. With `TerrainPolicy::trace`,
`TerrainLayerStats::memory` says what the tiles are kept for.

Released textures are filled again. To make one costs a tenth of a millisecond while the terrain loads and 1 to 4
on a busy GPU, so `TerrainPolicy::keptBytes` makes as many as a game will need at the start and keeps them: with
as much as `mostBytes` none is made in play (`TerrainLayerStats::texturesMade`), and the memory is the same all
the time.

A tile's resolution follows from the camera's pixels per metre (`terrainTileLevel` in `detail.hpp`): at Full
detail each of its pixels covers 0.7 to 1.43 of the screen's, and the painter fades the rock's details by it.

One light, the level's, lights the rock, the buildings and the models, and the sun's shadows are cast on the
GPU (`Appearance::shadows`) for all of them together, as the painter casts the rock's (its step 4) but on a
lattice at the screen's resolution (at most eight texels per unit; `Appearance::shadowDetail` takes half or
a quarter of that), fixed in the level and reaching as far beyond the view as the rock painted for it. The
lattice keeps what the rock and the buildings cast from frame to frame: it casts them again only where a tile
comes or goes or the buildings or what they take of the rock are replaced, where it comes to lie anew as the
view moves (in steps of 128 texels, with as many to spare around the view), or all over when the resolution or
the depths change. When only the light turns, the depth stays and the rays are cast again, over the view alone
(`Appearance::keepShadowDepth`); `RenderStats::shadows` says how much was cast and why. `shaders/rockDepth.frag` draws the rock's depth and `buildingDepth.frag` that
of the buildings set into the rock, the nearest staying.
`shadowMin.frag` keeps the nearest depth of its 4 x 4 and 16 x 16 blocks (`fullscreen.vert`), so that
`shadowMarch.frag` skips what cannot shadow a ray (the march is `shaders/latticeMarch.glsl`, shared with the
lamps and the models), and `shadowSoften.frag` softens the edges, along the rows and then the columns, as
softly on the screen as the painter at half its resolution; `terrain.frag` and
`building.frag` sample them depth-aware (`shadow.glsl`), as the painter does. Without rock the sun's ray is
the one the painter would cast with (`prkos::terrain::paint::shadowRay`). The test above prints what the
shadows cost and checks that they fall where the painter's do, that buildings and the rock shadow each
other, and that those kept are the ones cast anew after a building came, changed or went.

Lamps (`Appearance::lamps`) that reach the view are lights hanging where they are drawn, in the plane
characters move in or `Lamp::depthM` behind it, close to a rear wall or before the front. `LampSet`
(`src/lampSet.hpp`) chooses them and holds all the passes need to know of them. They light the rock, the buildings and the models as the sun does (`shaders/lamp.glsl`):
their light adds to the shading value with the level's diffuse share, by the inverse square of the
distance and fading out at their reach, so the rock answers it along the material's ramp and turns the
light's colour towards its own, and a building's material answers it as it answers the sun. All contribute even in crowded views.
The four highest priorities (power, projected distance and overlap) receive detailed surface
shadows. Near a tie with the next lamp the shadow fades continuously. The other lamps use lists
per 128 × 128 pixel tile and the same distance, material and normal response. Only the four
shadow channels need the lattice. A lamp with an `apertureRad` shines only into that cone around its
`direction`, with a soft edge; `fogShare` 0 keeps a lamp out of the fog, which takes a cone as it looks in
the picture: one turned far into the depth shines all round there. `lampMarch.frag` sends a ray from each texel within a lamp's reach to the
lamp (its depth changing in a straight line on the way), with the sun's skipping and bias, a lamp to a
channel, and `shadowSoften.frag` softens them. A shadow takes as much of a lamp's light as of the sun's.
The march, both blur passes and the models' cast shadows share the projected bounds of the lamps'
reach. These include the vertical stretch of the oblique view and room for blur and interpolation.
Overlapping areas are drawn once. When several areas cover most of the view, one draw covers it all.

A lamp with a `stripLengthM` is a strip along x and shines from all of it. On a surface its points' light has
an exact sum (`incidentLight` in `shaders/lamp.glsl`), so it costs no more than a lamp. Towards it
`lampMarch.frag` still sends one ray a texel, each of 7 x 7 texels to another point of the strip
(`shaders/strip.glsl`), and the softening, a mean over just as many, makes that the shadow of the whole strip:
sharp close to what casts it, wide and faint further away. The shadows the models cast are taken from four
points of it, each softened over the quarter it stands for, and those cast on the models from sixteen. In the
fog it is a segment (`aether::SourceShape::Segment`).

The light of a lamp that is `seen` is drawn as well (`shaders/lampBody.frag`): the diffuser of a strip in its
rail, or a lens, with a halo where no fog draws one (`Appearance::lampHalos`). Those behind the plane
characters move in are covered by whatever of the level stands nearer (the shadow lattice knows) and by the
models; the others lie over everything. What stands in front of a lamp is solid all the way back to the
lattice: a lamp the viewer cannot see lies in its own shadow, so a lamp under a ceiling must hang below the
ceiling's front edge as it is drawn.

A lamp a model carries (`Lamp::carrier`) casts no shadow of that model: the hand that holds it does not
darken its light. Four lamps add about 0.25 ms to a 1920 x 1080 view on the development machine's
integrated GPU, and about 20 ms to the game's 1280 x 720 on a GeForce GT 710 (`docs/PERFORMANCE.md`); the
test above checks that a building's roof shadows its rear wall from a lamp above it. A tile painted for `draw`
shows its picture until its replacement is ready.

The sky's light (`Appearance::sky`, `SkyLight`) stands for the level's sun and ambient light when a day
passes: a sun or a moon whose direction lights the rock (each tile's `TerrainShading` is pushed with it
instead of the direction it was painted in), the buildings set into the rock and the models, and casts the
shadows, and whose strengths and colours scale and tint the ambient light and the sun's (`skyLight` and `sunLight`
in `terrain.frag` and `surfaceLight.glsl`); the lamps' light stays as it is. The rock keeps the small
shadows of its own detail as they were painted in the level's sun, and the daylight lets the sun into
caves where it let the level's in. Without it the picture is the level's own to the pixel. A light that
turns from frame to frame makes the lattice cast its rays again in every frame: about 24 ms of a frame on a
GeForce GT 710 (`docs/PERFORMANCE.md`). `Appearance::shadowRay` lets the shadows keep the direction of an
earlier frame meanwhile (the game takes it from `prkos::sokrat::LightSteps`); give the same ray to
`TerrainLayer::prepare`, so that the rock it goes over is painted. A sky without direct light casts no rays.

For light from behind a building (negative z), set `Appearance::rearWallM` to the depth of
its rear wall. The building shader projects openings visible in the shadow lattice onto the
interior surfaces (`shaders/rearWindows.glsl`), and the characters take the same beams: lit where they
stand in one, dark beside it, and shading what lies behind them. `SkyLight::front` is the share of that
light which also falls from the front, so that faces turned to the viewer are not black.
`Appearance::rearFog` controls the light scattered along those rays.
This screen-space approximation assumes a single rear wall depth for the view. Include the
projected distance to that wall in the shadow ray's reach so off-screen ribs still cast shadows.
The regular shadow pass handles glazed roofs. The rear window pass filters the projected opening
over each floor pixel and leaves rays crossing those roofs to the regular pass.

The lattice has the screen's resolution, which is another one in every frame while the view zooms, so that all
of it is cast anew. `Appearance::stepShadowScale` lets it keep one of a ladder meanwhile
(`prkos::sokrat::ScaleSteps`): at most 1.6 times coarser than the screen's, never finer, and the screen's own
once the view rests. Its textures are made with some room to spare and kept for 20 s after a view that needed
them, since making them takes a busy GPU 20 to 40 ms.

Daylight (`Backdrop::daylight`, `prkos/geometry/daylight.hpp`; for a level `prkos::LevelDaylight`) says how
much of the sky and the sun reaches each point: less than all of it in a dark cave. It is uploaded as a
texture when it is another field than the last frame's, and the models take the ambient light times its sky
and the sun times its sun, looked up where they lie in the plane of the level: as much lower as they are
drawn higher for lying further back. Lamps are not changed. Neither is the rock, which the painter lights in
its caves (`terrain::scene::CaveLight`). Its third channel says where day comes at all
(`DaylightSample::day`, `prkos::daylightIn`): in rooms and tunnels under the ground without windows it does not,
and there buildings and models take the night's ambient light (`SkyLight::night`) and no sun
(`shaders/daylight.glsl`). The buildings take nothing else of the field.

Buildings set into the terrain (`prkos/procgen/buildings`: `Backdrop::buildings`, their triangles as
`extrude` orders them, and `Backdrop::cut`, what they take of the rock as
`buildings::cutField` samples it) are drawn against the rock in depth. The field is uploaded as one
four-float texture when it is another object than the last frame's, and every shader that draws the rock
looks it up (`shaders/terrainCut.glsl`): a point of the rock is mapped to where a building at its depth
would be drawn (a building lies `walkFrontM` lower and rises with depth, as the rock does), and where it
lies in what a building takes, less deep than that part reaches, `terrain.frag` does not draw it and
`rockDepth.frag` casts no shadow with it. The rock behind the building stays. After the rock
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
scratches) takes the growth fields of `assets/materials/ceramic`, more outside, on tops and along front edges, in patches.
The frames and ribs of windows are the same ceramic left clean (`MeshVertex::clean`): the palette's main
colour alone, about a quarter of the fine relief (`buildings::cleanRelief`) and none of the skin, the wear or
the minerals. The groove round a frame is not in the mesh: `MeshVertex::groove` says how far across it a pixel
lies, and `grooveSlope` bends the normal there by the mean slope over the pixel, so it fades from afar.
The glass of windows that have it, in roofs and rear walls (`Backdrop::glass`, `shaders/glass.frag`) is blended over its buildings once they are
drawn, lit by the sky alone; it is left out of the shadow lattice, so sun and moon shine through it, and out of
every view but `View::Lit`. The lattice takes everything to be solid behind its nearest depth, and so the front of
a roof would shut its windows. What is on such a roof (`MeshVertex::thin`) is marked in the depth it writes
(`shaders/latticeDepth.glsl`) and stops only light that passes through it or within about a quarter of a metre behind it, less and less
towards the far end of that, for a sharp end would show the lattice's texels as teeth along the shadow: frames
and ribs cast shadows, and light that came in through the panes goes on behind them.
Lamps cast into the buildings (`buildings::Stuff::Metal` and `Glass`) are drawn in the same list and lie in the same
light. Their vertices have a `normal[3]` of 0 and say in `settled` which lamp they are of; colours, roughness and
how strongly it burns come from `Backdrop::fixtures`, a small table on the GPU, so that a lamp is dimmed without
new triangles (`shaders/fixture.glsl`). Their glass is opaque: it hides what is behind it and glows where it burns.
Neither their metal nor their glass is in the shadow lattice: a lamp shadows nothing around it, from its own light
or any other, and the light of its room stays even. A `Lamp::bodyM` gives such a light its
size: near it the light grows no more, where a point's would burn out the branch beside it.
`showFittings(vertices, FittingView)` turns a mesh into what a tool shows of its lamps: without their glass, or all
in one stuff.
A change of the material uploads nothing. In Foundry `--focus x y width --channel albedo` captures the colour
without light, `uv` slanting bands cut through space, which break where a surface's place does, and `normal`
the normal the light takes.

Their triangles are one list, whose order is the picture. A pass is handed only those near what it draws, in
that order (`src/triangleRuns.hpp`: a box round every 512 consecutive ones; `engine.render.triangle-runs`), so
the buildings far from the view cost nothing. `RenderStats::buildings` says how many there were for each pass,
and `Appearance::nearBuildings` turns it off, to compare.

Buildings cast shadows as the rock does: their triangles go into the shadow lattice, where they are solid
behind their nearest depth, so a roof shades the inside behind it, a slab what hangs under it, and all of
them the rock and the models, from the sun and from the lamps. They lie in the sun's shadows as
well: `building.frag` lights the material with the ambient and the sun's part
(`buildings::ambientLight`, `directLight`), takes a shadow's share of the latter (`TerrainShading::light`)
and of both what does not get into a hollow (`buildings::openness`, in the vertex). In the contact the lattice keeps the rock, as the
picture does: the rock over the shell's edge takes the shadow of where it lies. The lamps light them with the
code the rock and the models use (`lamp.glsl`), by the material's normal, in the lamps' shadows. A lamp
adds as much, against a face turned to the viewer in full sun, as on the rock and on a model.

What the buildings leave where they meet the rock (`prkos/procgen/terrainContact`) needs no pass and no
shader of its own. On the rock it is painted into the tiles: `TerrainLayer::show` takes the layer, and when
only the layer changes, only the tiles that touch changed blocks are painted again, the old ones staying
until then. On the buildings each vertex holds how much minerals and sediment lie there
(`buildingVertices.hpp`: `buildingVertices(mesh, shell)`), and the shader mixes them into the material in the
rock's colours (`Backdrop::settling`, `terrain::paint::ochre::settling`). The rock's material has one roughness for all rock, so the traces
do not change it.

The level is seen in its oblique projection (`prkos::Perspective`, `Appearance::perspective`): a point `d`
metres further back is drawn `rise × d` higher (tan 10°, about 0.18, by default). A building's front lies
`walkFrontM` (a third of a metre on screen) in front of the gameplay plane, as the front of the rock's
walkable plates does, so it is drawn that much lower than its gameplay outline and a character stands as deep
on a floor as on the rock. It stands as deep as those plates (`TerrainPlacement::frontZ`,
`prkos::LevelTerrain::frontZ`), so that buildings and rock meet in one depth for the sun's shadows.

Lines on the buildings (`Backdrop::lines`, `src/surfaceLinePass.hpp`, `shaders/surfaceLine.vert`) are drawn after
them in a pass that first lays down the buildings' depth again (`depthOnly.frag`), since they are drawn in the
painter's order and leave none. A span is uploaded when its `revision` changes, is left out when its box is out of
view, and is drawn as strips that face the viewer, lifted off the surface by their radius. Without lines the pass,
its pipelines and its buffers do not exist.

## Models

`uploadModel` puts a `prkos::model::Model` on the GPU once: its vertices (position, normal, tangent, texture
coordinates, four joints and weights) and triangles in two buffers, its images decoded as the rest of the
renderer decodes PNGs, with mipmaps (base colour and emission in sRGB), and a material constant block per
part. A model has at most `maxModelJoints` (85) joints, so that a draw takes its whole palette (3 x 4
matrices) as one uniform push under SDL's 4 KiB; a rigid model is the one-joint case. Each frame `draw`
takes `ModelInstance`s: the handle, the origin on the gameplay plane, how far behind it, the palette and a
tint. A positive `glassGlow` highlights the face of an emissive lens and keeps its rim coloured.
The intensity travels in the fourth component of the material's emission uniform. Only uniforms are
uploaded per instance. `releaseModel` frees the GPU resources.

`shaders/model.vert` skins each vertex (linear blend) and places it as the buildings are placed: a point `dz`
metres behind the gameplay plane is drawn at `(x, y - rise × dz)` and lies at depth `lampDepth + dz ×
unitsPerMetre`, the depth the buildings and the rock use for the shadows (the gameplay plane is
`Perspective::gameplayDepthM` behind the rock's front). `shaders/model.frag` lights the model
(`shaders/surfaceLight.glsl`: the `Sun` block, daylight, the diffuse and specular light, the paint's colour in
shadow), in the shadows `model.vert` finds for each vertex: base colour, normal map, roughness and metal, occlusion and emission, and alpha masked or blended as the
material says. Daylight is looked up where the fragment lies in the level's plane.

For procedural surfaces, `uploadMaps` accepts a model containing one material and its images.
Use the returned handle in `ModelInstance::maps` on multiple meshes, and release it with
`releaseModel` after the last draw. The shared set supplies sRGB colour, tangent normals and
linear properties. Red stores thickness, green absolute roughness and blue the metallic
multiplier. The instance controls relief and transmission independently of alpha. The ordinary
model material still determines blending and face culling.

A model takes the rock's shading value in linear light, so that a face turned to the viewer in full sun shows
its material's own colour, lifted as the rock's ramp lifts a shadow (`rampLift`): the same light, and the same
shadow, look alike on both. Paint keeps its colour in shadow: a shadow takes less of its colour than of its
brightness (its chroma falls as the square root of the brightness), and light above white is compressed,
keeping its hue, instead of clipped.

The models are drawn after everything else of the level: a character walks in front of the buildings and rock
that bound the plane it walks in. They are drawn in one more pass over the level's picture,
with a depth buffer of their own, so that models in front of others hide them and a model's own limbs
are sorted (opaque parts first, blended ones after).

Their shadows are an approximation, found where they fall instead of drawn into the lattice: a figure is
thin and moves by less than a texel from frame to frame, and the shadow of every polygon it has, cast on
the lattice, flickered at its fingers, hair and edges. `ModelPass::upload` groups vertices by their
strongest joint. A skin can map these joints to larger parts with `uploadModel(model, shadowJoints)`.
A value of -1 leaves a detail out of the fit. Each group gets a capsule along the direction its vertices
spread most in, as thick as their root mean square distance from it. The renderer keeps the 32 largest
and drops those thinner than a sixth of the thickest. Each frame `ModelPass::capsules` moves them by their
joints' matrices, for at most 16 models and 96 capsules (`shaders/capsules.glsl`, a uniform block under
SDL's 4 KiB). A capsule's shadow is found analytically for any point and any light: where the ray towards
the light passes nearest to the capsule's segment, it takes all of the light within the capsule and less
over a soft edge as wide as the lattice's softening where it leaves the capsule, and three centimetres
wider per metre on. `modelShadow.frag` lays them over the shadow the rock and the buildings cast, into a copy
of it over the view (only where the boxes round the models can shadow, swept away from the sun as far as
its rays go, are the capsules looked at), and `lampModelShadow.frag` over the lamps'; the rock and the
buildings are drawn in those. A model takes the other models' shadows from their capsules too (not its own: a
face turned from the light gets none of it anyway). What the rock and the buildings cast on a model is found
at both ends of each of its capsules (`modelSamples.frag`): an end takes what the lattice holds where its
ray, followed on away from the light, comes to lie behind the rock (it is the same ray, so softened as the
lattice is), or where that leaves the lattice first, whether the ray towards the light meets anything.
`model.vert` spreads them over the model along each capsule, mixed by how near each lies. On a GeForce
GT 710 the game's demo (1280 x 720) draws a frame in about 9 ms with the models' shadows and 7 ms without
them; drawn into the lattice they took it to about 14.5 ms.

`drawModels` draws models alone in a `PlainLight` (a sun, an ambient light, lamps; no rock, buildings,
shadows or daylight), through the same pipelines and shaders: a tool's test course or an inventory.

Two batters (25 000 triangles, 55 joints and a bat each) add about 0.03 ms of encoding and 0.25 ms of GPU
time to a 1920 x 1080 frame on the development machine's integrated GPU; with no model a frame is drawn
as before, to the byte. `engine.render.models` (`prkosEngine/tests/modelProbe.cpp`) checks both and
compares her pictures in a level and in plain light with `prkosEngine/tests/golden/render.models.txt`; the
same program draws her in named poses anywhere in a level as PNG pictures, and measures the cost.

## Performance

Nothing is generated in `draw`. What a `Backdrop` shows is uploaded when it is another object than before. Terrain tiles are painted once per zoom level (about 10 ms for 512² on 16
threads, 48 ms on one) and kept as textures within a memory budget. See `docs/PERFORMANCE.md`.
