# Nursery 0.2

Nursery is the desktop workbench for the Prkos vegetation generator. Open the staged seed 241 example
or use **Open** to pick the purple Aster example or enter a version 4 plant file path. The editor uses the shared toolkit and the engine's plant shaders.
The studio and the generator work without a window.

## Build and run

From the workspace root with the usual [build dependencies](../docs/DEVELOPMENT.md) installed, run

```sh
cmake --preset release
cmake --build --preset release --target nursery nursery_tests nursery_field_tests nursery_field_gpu_tests
ctest --preset release -R nursery
build/release/bin/nursery
```

The build option is `PRKOS_BUILD_NURSERY`. On Windows start `nursery.exe` beside `SDL3.dll` and the
staged `assets` directory. The Linux executable needs SDL 3.4 or newer. The software renderer works
without a Vulkan device. Pass `--vulkan` to also allow a software Vulkan driver.

## Compare plants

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
- The software preview uses simplified flowers, grass and moss. GPU measurements require Vulkan.

## Repeat a view

```sh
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
in the adjacent menu. Save **Show in game** to use the scene in Seed & Sprocket.

Use `nursery --benchmark` for a hidden 1920 × 1080 editor run with 120 warm-up frames and 600
measurements at a fixed animation step. The reported wall time includes UI and presentation. GPU
pass time and the cost of the scene in a game must be measured separately.

With `PRKOS_BUILD_PROBES` enabled, build and run `nursery_grass_probe` on a hardware GPU. It
compares 10,000 blades, 1,000 ten-blade tufts and a 400-interval strip. The 1920 × 1080 pass runs
without soil, shadows, UI or presentation. Each run warms up for 120 frames and measures 600.
A clear-only run gives a baseline. The wide view includes a growth sweep. Medium and close views
pan over mature plants. All representations share the same camera, wind, contact and timing inputs.
CPU time ends at submission. The second timer includes submission and the wait for GPU completion.
Neither timer isolates GPU execution alone.
