# Nursery 0.1

Nursery is the desktop workbench for the Prkos flower generator. Open the staged seed 241 example
or use **Open** to pick the purple Aster example or enter a version 4 plant file path. The editor uses the shared toolkit and the engine's plant shaders.
The studio and the generator work without a window.

## Build and run

From the workspace root with the usual [build dependencies](../docs/DEVELOPMENT.md) installed, run

```sh
cmake --preset release
cmake --build --preset release --target nursery nursery_tests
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

## Repeat a view

```sh
build/release/bin/nursery --open assets/vegetation/flower.plant.json --panel C --export flower.mesh.json
build/release/bin/nursery --panel C --focus --inspect --limits --axes --time 2 --growth .63 --capture test.png
SDL_VIDEODRIVER=dummy build/release/bin/nursery --variants --capture variants.png
SDL_VIDEODRIVER=offscreen build/release/bin/nursery --vulkan --forms --capture forms.png
```

The export command can run without a display. PNG captures use a hidden window and fixed animation
inputs. Other controls include `--panel A` through `--panel D`, `--habitat`, `--depth` in metres,
`--wind` from -1 to 1 and `--touch` in degrees from -60 to 60.

Version 0.1 handles one flower family on local, flat test sites with rectangular obstacles. The
derived format belongs to this prototype. Foundry placement, gameplay, population streaming and
automatic sampling of real terrain are outside this version.

Use `nursery --benchmark` for a hidden 1920 × 1080 editor run with 120 warm-up frames and 600
measurements at a fixed animation step. The reported wall time includes UI and presentation. GPU
pass time and the cost of the scene in a game must be measured separately.

With `PRKOS_BUILD_PROBES` enabled, `build/release/bin/nursery_grass_probe` compares CPU deformation of
single blades, groups of ten and a three-row strip on a flat 100 m line under a shared gust and growth
front. It measures the geometry calculation only. It cannot predict GPU draw time or overdraw.
