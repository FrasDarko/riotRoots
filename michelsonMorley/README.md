# MichelsonMorley

For immediate playback without the editor, build the `aether-player` target and run
[`build/release/bin/aether-player`](app/player/README.md). It starts a tour of the six bundled
scenes. Hold the left mouse button in the image to move an extra light.

The desktop workbench of Aether effects: write an effect, put it in a preview scene with walls, slits and
lights, look at how Aether's light travels through the medium, compare two settings side by side, and
measure what a profile costs. It edits the same JSON the runtime loads (`prkos.aether.effect/1`) and runs
the effects on Aether itself (`prkos::aether`): the library, the simulation, the planner, the CPU
reference of the light transport and, by default in the preview, Aether's GPU passes
(`prkos::render::AetherGpu`, sharing the compositor's device when available).

It is built by every preset of the workspace (option `PRKOS_BUILD_MICHELSON_MORLEY`, on by default) and
runs from the release build like the other tools:

```sh
build/release/bin/michelson-morley                               # the session's documents and workspace
build/release/bin/michelson-morley --open effects/furnace-burst.json --step 9
build/release/bin/michelson-morley --workspace lighting --open michelsonMorley/scenes/fog-chamber.scene.json
build/release/bin/michelson-morley --no-session --demo slit-wall --frames 240 --capture slit.png
build/release/bin/michelson-morley --gpu-report ~/aether-report    # performance page: CPU against GPU
build/release/bin/michelson-morley --gpu-compare ~/playback --scene fog-chamber
build/release/bin/michelson-morley --gpu-display ~/display --scene crawler-beam
```

Options: `--content <folder>` (the content root), `--open <file>` (relative to the content root,
repeatable), `--workspace effect|scene|lighting|performance`, `--step <k>` (pause at step k),
`--channel <name>`, `--frames <n>` (that many frames, then quit; a demo first runs to its end), `--hidden`,
`--capture <png>` (the window after the last frame), `--clean-capture <png>` (the preview alone, without
handles), `--demo <name>` (a scripted flow for pictures, listed in [app/README.md](app/README.md)),
`--no-session`, `--gpu-report <folder>` and `--quick` (below), `--version`.

`--gpu-report <folder>` opens no window: it plays every scene of `michelsonMorley/scenes` at its busiest
moment at Low, Medium, High and Ultra, and an instance series, draws each state on the CPU reference and
on the GPU passes, and writes `index.html` (tables, charts, the GPU's picture, the CPU's and their
difference), `report.json` and `img/` into the folder. GPU times are fence times (see below). `--quick`
measures Low and Medium only, fewer frames, at 640 x 360: for a software driver such as lavapipe. The page
names the adapter and the checkout's commit, so reports of two computers can be put side by side.

`--gpu-compare <folder>` runs a short windowless comparison at Low, saving `compare.json` and PNGs.
Use `--scene <id>` to select one scene. The default set is Fog Chamber, Crawler Beam and Night Sequence.
Each case warms up once and measures three frames with a 250 ms pause before each. The first six cases
hold the simulation still at 640 × 360. They compare Low with three grid limits (195 × 126, 128 × 84,
96 × 63), then request direct shadows and reuse at 128 × 84.
The last advances one step per frame at 480 × 270. Check `direct` and `cacheHits` for the actual path.
`totalMs` includes the simulation step when advancing, rendering, readback and display conversion.
It excludes the pause, saving the PNG, the window and presenting the image. All times are medians.

`--gpu-display <folder>` compares the same advancing steps at 480 × 270 with CPU display conversion
(`play`) and a GPU display texture (`display`). Both render Aether on the GPU. The second keeps the HDR
picture on the device, applies the stand-in scene, bloom, exposure, tone mapping and sRGB conversion,
then waits for the frame fence. Its `gpuMs` includes those passes. The verification download happens
after timing. `meanAbsoluteRgb8` and `maxAbsoluteRgb8` compare RGB bytes across all three measured
frames. Each variant has independent simulation and GPU caches. The order alternates at each step,
with 250 ms before each submission. When the last frame has bloom, two additional GPU submissions
at that step isolate its cost with the same lighting recomputed. The windowless figures exclude
the compositor copy, window drawing and presentation.

During playback, **View > Playback light grid** sets a separate light budget. The default limit is
128 × 84 cells. The direct shadow switch allows harder shadows for up to four disc lights. Complex
emitters use R-HRC. Pausing restores the selected picture profile and the full solver. The CPU
reference remains available from View and takes over when the GPU cannot draw a requested channel.
The GPU compositor copies the final playback texture on the same device. Live playback overlaps CPU
simulation with one outstanding GPU frame and waits before reusing its render targets. Probes, HDR views, paused
comparison frames and clean captures still have CPU-readable data.

The content root is `--content` when given, else the one the session remembers, else this checkout's
`assets/` (compiled in). It edits the sources, never the copy staged beside the executable.

```
michelsonMorley/
  studio/   head-less, unit-tested, no SDL or ImGui: documents, history, saving and reloading, the
            catalog, preview scenes, obstacles and their masks, the clock, the preview run on Aether,
            display, profiles, comparisons, measurements, recovery, the session
  view/     the SDL side: pictures decoded for Aether, preview images on the window's compositor, dialogs
  panels/   one file per panel or bar, drawn with Dear ImGui; one file per workspace
  app/      main(), the command line, the window and its frame loop, the workbench that wires the studio
            together, the preview as the window runs it, scripted demos
  tests/    the studio's unit tests (`MM_TEST`) and the window's smoke tests (label `gui`)
```

The generic widgets (the ImGui lifetime, the graph editor, the parameter panel) are the
[toolkit](../toolkit/README.md)'s, shared with Foundry and Puppetworks.

## The workspaces

Open a file from the Library with a click, from File > Open or Open Recent, or from the document
tabs. The highlighted tab is the target of Save, Undo and Close. Opening an effect selects Effect and
previews it alone, paused at 0.15 s on first use. Switching tabs restores each document's clock,
selection, preview events and temporary values. Edit Definition in Scene keeps the scene in view.
Preview Solo switches to the effect, and Scene returns to the scene's own instances.

New selects the main emitter in Advanced. In Scene > Add Effect, choose Save and add to place a new
effect that has no file yet. Save As on a saved effect assigns the copy a distinct id when the original
would otherwise share it. Text edits go directly into the working document. Ctrl+S validates and saves
them, and Save Draft preserves unfinished JSON locally. Reset Scene clears temporary events and
parameter values in the current preview.

**Effect.** The effect's tree (parameters, textures, emitters, lights, medium events), the Inspector in
three modes (Artist with the effect's parameters, Advanced with every field of Aether's schema, Text), the
texture panel with its flipbook frames, the effect's timeline with a curve editor. A field that does not
validate keeps the last valid preview and shows Aether's message on the field.

**+ Light** adds a warm disc flash at the effect origin and opens Advanced and Curves. The flash
starts at time zero and fades over 0.6 seconds. Set `start`, `duration`, `colour`, `radius` and
`intensity` in Advanced. The `overTime` curve multiplies intensity over the duration. A duration
of zero uses the first key throughout playback. The preview shows the light in the medium.
With `alsoIn3D` enabled, a non-directional disc can also light game surfaces. **Scene → Add Light**
places an independent light in the preview scene.

**Scene.** The preview scene (`michelson-morley.scene/1`): instances of effects with their values,
obstacles (block, disc, segment, polygon, grating, slit wall) with their roles for light, collision and the
front mask, lights, fog, the camera, tracks and events. Viewport tools select, move, rotate, scale and add
obstacles. An edit on a paused frame offers Inspect Lighting (the same simulation step with the new
obstacles) or a replay from step 0.

**Lighting.** The channels of Aether's reference (Final, HDR, Emission, Coverage, Density, Velocity,
Transmittance, raw R-HRC light, lit fog, the sharp and soft layers, bloom), each with its display scale;
the contribution switches with their owner; the display settings, applied once; the pixel probe on a
paused frame; a guided first experiment from a uniform medium to a slit wall; A/B comparison with the
differing inputs listed before the pictures, and a clean PNG with a JSON of its inputs.

**Performance.** The quality profile: every target Aether plans, requested against accepted with the
reason of each difference, the memory budget and the quality step, applied with Apply and kept on a
refusal; profiles are documents (`michelson-morley.profile/1`). Performance Lab runs series of 1 to 100
instances on its own thread and reports P50, P95, P99 and the maximum, as CSV and JSON.

## Files

| Where | What |
| --- | --- |
| `assets/effects/` | the effects and their textures (`textures/README.md` says which pictures are placeholders) |
| `assets/michelsonMorley/scenes/` | the starting preview scenes |
| `assets/michelsonMorley/profiles/` | quality profiles |
| the user's folder (`SDL_GetPrefPath("SeedAndSprocket", "MichelsonMorley")`) | the session, recovery drafts, thumbnails, diagnostics, captures, measurement reports |

Saving writes a temporary file and renames it, after checking that the file on disk is still the revision
the document started from. A file changed outside is adopted when there are no local edits and opens the
conflict dialog when there are.

## Versions it reads

| Document | Schema | A newer one |
| --- | --- | --- |
| effect | `prkos.aether.effect/1`, Aether's own (`prkosEngine/aether/schema/effect.schema.json`, compiled in) | opens read only, with the reason |
| preview scene | `michelson-morley.scene/1` | opens read only |
| quality profile | `michelson-morley.profile/1` | opens read only |
| session, drafts, diagnostics | `michelson-morley.session/1`, `.draft/1`, `.diagnostics/1` | what can be read is used |

It builds with the workspace's SDL 3 and Dear ImGui 1.91.9 (the toolkit's).

## Working with an AI tool in VS Code

The tool writes the effect's JSON; MichelsonMorley notices the file change, validates it with Aether and
shows it. A file that does not validate keeps the last valid preview, and every problem stays on its field
(JSON pointer, line and column). A change outside while there are local edits opens the conflict dialog,
which never overwrites either text silently. For the tool, Edit > Diagnostics... copies a report to the
clipboard or exports it to the user's folder: the schema, revisions, every problem by field, the checks
Aether could not run, what the app can and cannot do, and the preview's seed and step, with no absolute
paths. `aether-validate <effect.json>` runs the same validator from the command line.

## What it does not show

The preview is Aether's CPU reference or its GPU passes, not the game's renderer. Where a feature needs
something Aether does not have yet, the window shows it disabled with the reason instead of imitating it:

- GPU timer queries: SDL3 GPU has none. GPU times are fence times, from a submission until its fence
  signalled: an upper bound of the GPU's work, labelled so. Drawn by the CPU reference, GPU columns read
  N/A. While paused on the GPU every pass is also timed on its own (the Profile panel's passes table).
- GPU particles and a medium kept on the GPU: the GPU draws frames of the CPU simulation; the medium's GPU
  step is timed from the CPU's state. The Density, Sharp and Soft channels are drawn by the CPU reference
  (the GPU path does not keep them), and the frame says so.
- 3D shadows, 3D surfaces, `alsoIn3D` and the 3D shadow resolution of a profile: no link to the 3D
  renderer.
- Temporal filtering, the upscaling switch and overdraw: not in Aether's CPU reference (the 1:1 light
  source channel is offered instead of the upscaling switch).
- Separate obstacles for particles and for the flow: Aether takes one collision mask.
- Restoring a frame: Aether has no snapshot, so a jump replays from step 0.
- Textured particles in the CPU reference: splats are drawn without their atlas.
- The probe's sample id: Aether's reference frame has no id per cell.
- Aether's measured memory: its telemetry repeats the plan, so memory is shown as planned (an estimate)
  beside the whole process's measured memory, and on the GPU what the GPU path created for the plan.
- A budget from SOKRAT: none is connected; profiles are local and say so.
- Bloom, exposure and tone mapping are owned by the preview, because no game renderer is connected.

Times measured here are times of this computer: of the CPU reference, or fence times of Aether's GPU
passes. They are no evidence of the game's frame time.

## Building and connecting it

Where the workspace connects it:

- `CMakeLists.txt`: the option `PRKOS_BUILD_MICHELSON_MORLEY`, the toolkit added when it is on, and
  `add_subdirectory(michelsonMorley)` after Puppetworks.
- `prkosEngine/CMakeLists.txt`: Aether (`prkos::aether`, part of `prkos_engine`); its shaders are compiled
  with the renderer's (`prkos_compile_shaders`, into `shaders/aether/`).
- `tools/checkLayers.py`: `MICHELSON_MORLEY_FOLDERS`: `studio` none, `view` studio, `panels` and `app`
  studio, view and each other (the panels draw the workbench of `app/`, and the demos and the layout use
  the panels), `tests` studio; `studio` is head-less (no SDL, no ImGui, only the toolkit's head-less
  headers), and nothing here includes Foundry, the game or Puppetworks.

The tests are named `michelsonMorley.studio.<case>`, one per `MM_TEST` in `tests/*Tests.cpp`; the window's
smoke tests carry the label `gui`, skip without a desktop (exit 77) and run one at a time.

The work order's acceptance scenarios that need only Aether run head-less on the content's own scenes
and effects (`tests/acceptanceTests.cpp`): P04 the paused wall and slits, P05 each obstacle role alone,
P06 the furnace's flipbooks without R-HRC, P07 the Crawler's beam and a source in the margin, P08 ten
explosions and a replay, P09 a camera cut, P10 transfer grids and profiles. P01 to P03 (documents) are
`documentsTests.cpp` and `watchTests.cpp`, P11 (an interrupted series) `labTests.cpp` and
`performanceTests.cpp`. P12, the same effect in the game, waits for the game to create Aether's effects.
