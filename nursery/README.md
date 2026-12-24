# Nursery 0.4

Nursery is the desktop workbench for the Prkos vegetation generator. Open the staged seed 241 example
or use **Open** to pick the purple Aster example or enter a version 4 plant file path. The editor uses the shared toolkit and the engine's plant shaders.
The studio and the generator work without a window.

## Build and run

From the workspace root with the usual [build dependencies](../docs/DEVELOPMENT.md) installed, run

```sh
cmake --preset release
cmake --build --preset release --target nursery nursery_tests nursery_field_tests nursery_field_gpu_tests nursery_construction_tests nursery_assembly_tests nursery_material_gpu_tests
ctest --preset release -R nursery
build/release/bin/nursery
```

The build option is `PRKOS_BUILD_NURSERY`. On Windows start `nursery.exe` beside `SDL3.dll` and the
staged `assets` directory. The Linux executable needs SDL 3.4 or newer. The software renderer works
without a Vulkan device. Pass `--vulkan` to also allow a software Vulkan driver.

## Assembly

Open the aster and choose **Assembly**, or run
`build/release/bin/nursery --assembly --open assets/vegetation/aster.plant.json --organ petal.4 --bloom --graph`.
The assembly starts from the current species on open ground. Switching tabs preserves the draft.
**Rebuild** replaces it with the current species after confirmation.

Choose **Assembly** > **Open** > **poppy** > **Open file** for the editable four-petal
example. Select **Flower head** and press **Flower** to frame the bloom.
Choose **iris** in the same dialog for a violet iris with three upright standards,
three hanging falls and a fan of narrow leaves. Select a leaf and choose **Surface**
to inspect its profile. **Local surface** marks a part with its own recipe.
To start in the same view from the command line, run
`build/release/bin/nursery --document assets/vegetation/poppy.assembly.json --organ head --bloom --growth 1`.
Select **Centre** to switch between the original disc and **Stamens and pistil**.
The centre size scales the entire group. The pistil has its own radius and colour,
and the centre pigment colours the filaments and anthers. Distant views combine the
stamens into one disc.

- Select a leaf, petal, stem or centre in the tree or on the plant. Drag a gold tip to
  rotate and resize a leaf or petal. The green dot marks its joint. **Connection graph**
  shows a clickable path to the parent. Select the flower head to edit the whole ring.
- **Save as** stores a self-contained `.assembly.json` with species traits, surfaces and
  local overrides. Use **Open** or `--document path.assembly.json` to restore it.
  The assembly is a design preview. Field and game exports still use the v4 species.
- With a GPU, **3D surfaces** uses the Library generators for petals and leaves.
  Edit their shared surface or tick **Local surface** for only the selected organ.
  Choose **Surface** to edit the profile, material and modifier order, or **Shape** to
  return to the organ controls. **Use Library shape**
  copies the current Library recipe. **Reset surface** restores the default recipe.
  Expand **Pigment layers** to change the basal spot strength, reach, colour and veins.
  **Leaf anatomy** selects pinnate or parallel veins and sets their curvature and the fold.
  On a pinnate leaf with **Lobes**, the cut count and stagger also determine branch spacing.
  **Add vein colour and relief** adds two editable layers. Expand **Material stack** to add,
  reorder or remove colour, height, roughness and thickness layers. Select the affected
  region using a mask and adjust strength and reach. Heights become tangent-space normals.
  Thickness controls light through the back and rim of a surface independently of opacity.
  **Opacity** uses 3D alpha blending. The projected side view remains opaque.
  These controls also work in Library. The final colour includes the part's pigment tint.
  Use **Add Ruffle** under **Modifier order** to adjust folds, edge waves, asymmetry and phase.
  Move it after **Depth** so compression preserves the folds. In Library, check **Ruffle**
  to append it to the stack. The phase is fixed in degrees, independent of wind and time.
  For a lobed leaf choose **Add Lobes** or check **Lobes** in Library. **Cuts** sets
  the number of incisions on each side, **Cut depth** controls the narrowing and
  **Stagger** shifts the sides relative to one another in fractions of a repeat.
  The editor inserts Lobes before bending and twisting. Select **Leaf 4** on the
  poppy to compare a local leaf recipe with the shared one on **Leaf 1**.
  The Sun slider is a preview setting. Use `--clean` to hide the bindings for a capture.
- In automatic mode small plants switch to the existing 2D assembly. Software displays
  the 2D geometry with the same attachments and basic edits. 3D material effects and
  surface modifiers are visible in 3D only.
  Use `--assembly-2d` to force the 2D preview or `--modifiers` to open the surface controls.

## Construction library

Choose **Library** for the [shared construction module](../prkosEngine/procgen/construction/).
**Open** has examples for a leaf, a loft and an ellipsoid. **Save as** saves a
`.construction.json` recipe. An existing file needs a second click to replace it. **Reset** starts
from the default profile. These are stand-alone constructions. The flower editor continues to
use its existing plant format.

- Drag green handles to change the width profile. The gold handle moves the tip and sets length.
  The numeric controls change the same parameters. **Fit shape** returns to the centre.
- Select an entry from the shared [material table](../assets/materials/surfaces.json).
  Gradient blends the two pigments. Texture adds the ceramic pack's greyscale tone in local UVs.
  Sun adjusts the renderer's directional light in 3D. The 2D projection has baked colour.
- Automatic uses SOKRAT scale steps. The other modes force either 3D resolution, the 2D
  projection or all three side by side. Software rendering always uses the projection.
  New surfaces are built in the background. The last completed model remains on screen while editing.

## Surface detail and memory

Library and Assembly share one cache of GPU maps. The Assembly view reports resident sets
and MiB, including mipmaps. The 32 MiB budget covers these maps only. Geometry, framebuffers,
driver allocations and temporary CPU memory are separate. A single background job bakes
the next missing set while the closest available set or the material tint remains visible.
Screenshots and benchmark runs wait for the requested maps. Unused sets expire after 180
surface frames and the least recently used ones can be released sooner to stay within budget.

The longest visible use of a material selects the map height. Below 160 pixels only the
128-pixel colour map is needed. At 160, 320 and 720 pixels the requested heights are 256,
512 and 1024. Narrow blades use fewer horizontal samples. Relief and thin-surface lighting
fade with projected size. Assembly switches to the existing 2D preview below 112 stem pixels
and returns to 3D at 128 pixels to avoid flicker near the transition.
The field continues to use its own distant coverage and colour bands.

### Development in Assembly

Jump to **Leaves**, **Bud**, **Opening** or **Bloom** to pause at a stage, or drag
**Growth** and **Time** separately. **Duration** sets seconds from emergence to flower.
Restart plays the cycle from zero. At full bloom the shape remains open and wind continues.
The preview stops development here. It has no death, fruit or automatic reset.

Blade controls progressively extend and widen with the stem. Petal timing follows the
existing seeded schedule. A folded, upright bud turns towards each authored direction
and opens to the original surface. The close 3D view interpolates the control poses,
while the distant 2D preview retains its simpler growth animation.

### Movement in Assembly

The close view skins each swept surface to five stations. The stem drives the head,
then each attached blade inherits motion and adds local gusts, delayed bending and twist.
Wind and Touch work during playback and on a paused image. Time jumps use a bounded
half-second warm-up. Medium-sized organs use one spring pair, then switch to the original
rigid approximation below 90 pixels. Distant plants retain their existing
procedural animation and aggregate field representation.

### Fine surface lighting

Use the Folds, Fibres and Noise masks on colour and height layers. Fibres fade at low
texture resolution. Occlusion layers author blocked light (0 to 1) using the same masks.
The generator stores visibility in the alpha channel of the existing packed properties map.
The 128-pixel colour-only tier omits relief and occlusion.

At close range each petal uses at most one neighbour selected when the assembly changes.
The changing angle between their tips darkens the overlapping side near the base. This is
a local lighting approximation and does not compute a shadow map. The last height and
depth controls of the head curve also position the composed centre.

### Layered flowers

Open poppy, iris, tulip, daisy or rose from Assembly. Choose **Flower head** and **Shape**.
**Layered bloom** distributes up to 32 slots across up to eight rings or one spiral. The
three points of **Head curve** control radius, height and depth from outside to centre.
Openness reduces radial spread and raises tips. Each layer adjusts rotation, length, overlap,
tilt and height. The seed fixes variation. Local edits still follow the numbered slots,
so changing a layer count can move an override to the next layer. The small preview uses
the same petal directions and a simplified centre. The game plant format stays unchanged.

For opaque layered blooms with the centre in front, Assembly submits the stem and
blade meshes in reverse order. Equal-depth fragments keep the first surface drawn.
The mesh upload reverses triangle order once, preserving winding and the original
appearance where a petal folds over itself. Early depth testing can then skip shading
hidden layers. Translucent assemblies and recessed centres keep their original draw order.
Selection, material sharing and the 2D preview use the authored order.

To measure a moving flower at close range, run
`build/release/bin/nursery --document assets/vegetation/rose.assembly.json --organ head --clean --bloom --time 2 --wind 0.74 --benchmark`.
Add `--growth 1` for the same view with playback paused.

### Swept leaves and petals

Select **splineSurface** in Library or **Surface type** in Assembly. Expand **Spline surface**
to insert axis points or edit tangent vectors in units of organ length per segment. Section
positions run from 0 to 1. They need no corresponding axis point. Choose Flat, V-fold,
Concave or Convex, then adjust half widths, curvature, fold, twist in degrees, lift, edge curl
and thickness in units of radius. The axis bends first, sections rotate with the transported
frame and Lobes and Ruffle modify the contour in their listed order. Old profiles keep their
original behaviour.

The side camera selects one of five mesh tiers. Midpoint and slope tests target 1, 0.5 or
0.25 pixels of error with caps of 128 longitudinal and 32 lateral intervals. A single
double-sided sheet becomes a closed rim above 1.5 estimated pixels of authored thickness
in the detailed tiers. The thickness texture still controls light transmission.
Changing pigment parameters reuses the geometry. Only currently used Assembly meshes
remain resident. The distant projection uses the original simplified silhouette.

## Compare plants

- Scroll over a view to zoom around the pointer. Drag to pan. **Fit plant** resets the camera.
  **Frame bloom** centres the selected flower. A plot shows its chosen geometry and triangle count.
- **Same genotype** shows the same seed on open ground, against a wall, under a platform and in an
  alcove. **Four forms** previews each generator shape in isolation. **Seed variants** compares the
  current seed and the next three. The clock, camera scale and controls are shared.
- In **Species**, clear **Lock** to type a seed. **New** explicitly advances to the next seed. Set the
  stem dimensions, leaf count, flower and pigment. Mark required leaf nodes to keep them in every
  accepted form. **Save as** writes the editable base species to a file path.
- In **Habitat**, change the wall offset, platform end, ceiling, width and depth. Move the obstacles
  out of the flower plane to see the same silhouettes without a collision. Light and its horizontal
  gradient affect the score. Moisture changes the density estimate.
- Click a plot to select it. Double-click to enlarge it or return to the grid. **Inspect** lists
  candidate scores, reasons for rejection, retained leaves and the selected mesh. **Export** writes the
  selected derived form, including its mesh and animation bindings, to a second JSON file.
- **Restart** grows the plant from its root. Drag **Growth** or **Time** to pause and inspect a pose.
  Wind and contact are signed. Hold the right mouse button to test local contact in one view. The
  white guide follows the resting stem, the amber guides show its two limits. Shadows are contact
  shadows at the root.

## Field

Open **Field** to see the current species and an Aster on a rolling meadow. Drag to pan, scroll to
zoom and hold the right mouse button near a root to push plants on the ground plane. The Touch
slider adds a second contact at the centre of the view. Wind, time and growth use the same timeline
as the four plots. **Restart** sends a growth front along every surface.

- **3 km** creates a flat test with 300,000 grass sources at full clearance plus seeded flowers.
  Zoom out for the per-patch coverage bands. Choose flower and grass detail independently. With
  both on automatic, SOKRAT can lower the effective selection scale under sustained load and
  restore it after recovery. The Submit readout measures CPU work before presentation in groups
  of 60 frames. Static buffer counts exclude render targets.
- **100 m flat** fits the reference support to the window and removes flowers and the two extra
  planes. **Meadow** returns to the centre of the hills. **Cell borders** marks the ground plane
  every 8 m. Turn off **Depth planes** to isolate the ground.
- **Headroom** bounds growth on the ground plane. At 4 cm only the moss remains there. **Moisture**
  changes the moss mask on every surface. Release a slider to rebuild the field on a worker.
- Choose **Blades**, **Tufts** or **Strip** to compare representations. **Automatic** selects them
  independently per plane. The frame panel counts source blades in submitted patches, including
  the culling margin. Triangle and call counts cover the entire field pass including soil.
- In Field, **Export** writes a versioned `prkos.vegetation` library with the current open-ground
  species, the Aster example when distinct, both mesh resolutions, animation bindings and the
  grass profile. **Open** loads that library. **Reset** returns to edited species and default field
  controls. Use the other tabs for individual species files and selected-form exports.
- The software preview uses the same flower LOD choices and simpler shading. GPU measurements require Vulkan.

## Repeat a view

```sh
build/release/bin/nursery --construction --surface-lod compare --capture compare.png
build/release/bin/nursery --recipe assets/vegetation/leaf.construction.json --capture leaf.png
build/release/bin/nursery --open assets/vegetation/aster.plant.json --bloom --capture bloom.png
build/release/bin/nursery --stress --flowers coverage --benchmark
build/release/bin/nursery --stress --flowers reduced --benchmark
build/release/bin/nursery --open assets/vegetation/flower.plant.json --panel C --export flower.mesh.json
build/release/bin/nursery --panel C --focus --inspect --limits --axes --time 2 --growth .63 --capture test.png
SDL_VIDEODRIVER=dummy build/release/bin/nursery --variants --capture variants.png
SDL_VIDEODRIVER=offscreen build/release/bin/nursery --vulkan --forms --capture forms.png
build/release/bin/nursery --export-library meadow.library.json
build/release/bin/nursery --library meadow.library.json --time 2 --growth 1 --capture field.png
build/release/bin/nursery --field --camera 51 --zoom 2.2 --headroom .3 --moisture .8
build/release/bin/nursery --flat --grass strip --cells --growth .5 --capture strip.png
```

The export command can run without a display. PNG captures use a hidden window and fixed animation
inputs. Other controls include `--panel A` through `--panel D`, `--habitat`, `--depth` in metres,
`--wind` from -1 to 1 and `--touch` in degrees from -60 to 60.

Field uses repeatable test contours. To see the same library on actual rock, open a saved level in
[Foundry](../foundry/GUIDE.md#vegetation), turn on **Vegetation** and enter the exported filename
in the adjacent menu. For close 3D surfaces, save your `.assembly.json` beside the level and
use that filename directly, or select **Nursery mix** for the [five bundled assemblies](../assets/vegetation/nursery.garden.json).
Apply **Show in game** and save to use the scene in Seed & Sprocket. See the
[example level](../assets/levels/examples/nursery.json).

Use `nursery --benchmark` for a hidden 1920 × 1080 editor run with 120 warm-up frames and 600
measurements at a fixed animation step. The reported wall time includes UI and presentation.
For Assembly and Library it also prints peak resident surface map bytes including mipmaps,
the final number of resident sets and how often the byte count changed after warm-up.
Only the benchmark waits for the GPU to finish each frame to bound queued work in the hidden
window. This measures a serial frame and includes the wait. GPU pass time and the cost of the
scene in a game must be measured separately.

With `PRKOS_BUILD_PROBES` enabled, build and run `nursery_grass_probe` on a hardware GPU. It
compares 10,000 blades, 1,000 ten-blade tufts and a 400-interval strip. The 1920 × 1080 pass runs
without soil, shadows, UI or presentation. Each run warms up for 120 frames and measures 600.
A clear-only run gives a baseline. The wide view includes a growth sweep. Medium and close views
pan over mature plants. All representations share the same camera, wind, contact and timing inputs.
CPU time ends at submission. The second timer includes submission and the wait for GPU completion.
Neither timer isolates GPU execution alone.

## Meadow Lab

Run `build/release/bin/seed-and-sprocket --meadow-lab` to play the
[30 m example](../assets/levels/examples/nursery_meadow_lab.json). The
[garden](../assets/vegetation/meadow.garden.json) combines five existing Nursery assemblies
with a painted Grass Patch. The [meadow generator](../prkosEngine/procgen/vegetation/README.md#composed-meadows)
uses the local arc and depth for the ground cover, grass and both flower rows.
To preview the same placement in Foundry, open the level and press **P**.
The garden file holds the zone settings. Keep the bed's **Flowers** on and global **Flowers** off.

## Grass Patch

Open the independent brush workbench with `build/release/bin/nursery --grass-patch`. To edit an
existing file, use `--profile assets/vegetation/meadow.grass.json`. The presets share a preview
footprint so that changing style keeps every stamp in place. The side view uses the two game
layers and a 1.75 m figure. Smaller windows have a **Plan view** switch.

Open **Ground Cover** and clear **Show tall grass** to inspect the floor. **Base strength**
sets its opacity. **Turf mix** moves from scattered leaves on ochre earth to dense green fans.
**Low growth** controls how much of the carpet remains across the bed. **Soil exposure**
opens bare patches between roots. **Humus** deepens the soil under each crown and **Contact
shadow** darkens the points where the blades meet it.

Raise **Ground fade** to soften the transition from the painted edge to bare ground.
**Edge breakup** varies that transition with the turf. The cover fades to zero around the
bed's perimeter and stays continuous across page seams. **Tile size** sets the scale of the
painted detail in metres. **Detail contrast**, **Soil** and **Moss** adjust the finish. These edits
are live. Switch to **Grass** to edit the brush, silhouette, blades and wind.

**Ochre meadow** starts at 0.79 m. Each profile uses the same overlapping crowns. Roots
stay inside the painted area and the arched leaves can extend beyond it. At close range
two rows grow in front of the figure and one behind it wherever the footprint allows.
**Height** sets the nominal height in metres, up to 0.90 m. Under **Blade atlas**, **Fan
spread** opens each crown sideways and **Tip drop** bends the outer leaves back toward the
ground. **Undergrowth** adds up to one shorter leaf per main blade. **Repeat length** controls
both crown width and root spacing. Change **Blades / repeat** to adjust density without
moving the roots. **Duplicate** keeps the original preset available.

The preview draws from six 768 × 512 crown textures per profile. They include folded
leaves, contact shadows and narrow translucent edges. After you release an atlas slider,
the last preview stays visible while **Baking...** appears in the footer. The finished
texture is shared by all stamps. Changing a colour updates the material immediately.

Choose **Move**, **Stamp**, **Stroke**, **Polygon** or **Exclude** above the plan. **Erase** cuts
the union of earlier strokes. Finish a polygon with a double-click. **Reshape selected** applies
the new brush to a previous stroke. **Fine grid** changes the whole surface from 16 to 32 cells
per metre. **Set reference** freezes time for **Before**. Each slider drag is one undo step.
The footer shows submitted geometry counts. It does not measure GPU execution time.

**Save** writes the open profile. **Export** writes the named destination. Both include the
version, ID, seeds, brush, palette, ground cover, wind, coverage-preserving mip chain and checksum. The
test stamps belong to the preview. To place grass in a level, use [Foundry](../foundry/GUIDE.md#grass-patch).
**Reload** keeps the previous profile if validation fails.

### Editing a Meadow

Open **Grass Patch** and select **Meadow / Bujna**, **Pitoma** or **Divlja**.
The profile can also be opened directly from the project root.

```sh
build/release/bin/nursery --profile assets/vegetation/bujna.grass.json
```

Scroll the tab strip for Ground, Short grass, Edge, Tall grass, Rosettes,
Flowers, Material and Wind. Solo changes the preview. Enabled changes the
exported profile. The section slider moves the measurement plane along the walk.
The white line on the plan marks the walk and the blue line the rosette band.
The figures provide a 1.75 m reference and a moving Crawler contact proxy.
The Overdraw display accumulates the triangle footprints on each side before
alpha clipping. Use the normal display for timings.

Duplicate a profile and use **Export** to write a standalone file. Place it next
to the level or in the vegetation directory and load its filename in Foundry.
Use **Set reference** followed by **Before** to compare at one frozen time.
