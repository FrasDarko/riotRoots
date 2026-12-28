# ATLAS

ATLAS is the optional in-game development console for Seed & Sprocket. The console runs a bounded
preview pool independently of the game's Aether instances. The pools share the world masks, camera,
lamps and optical solve. Stress runs isolate their effect products and density.
The SOKRAT quality governor and renderer continue to own their respective decisions.

## Run

Use the repository's [Linux dependencies](../docs/DEVELOPMENT.md) and run from the workspace root.

```sh
cmake --preset atlas
cmake --build --preset atlas -j4 --target seed-and-sprocket atlas-tests atlas-ui-tests atlas-preview-tests atlas-recorder-tests
ctest --preset atlas -R '^atlas[.]'
build/atlas/bin/seed-and-sprocket --atlas panels
```

For offline configuration pass `-DPRKOS_IMGUI_DIR=/path/to/imgui-1.91.9b`. The preset enables
`PRKOS_ATLAS` and `PRKOS_ATLAS_DEEP`. The latter adds the timed grass diagnostic and support for
the optional Linux timestamp provider. The snapshot bridge needs a separate opt-in. The
`shipping` preset excludes all three, even with cached development options. See the
[monitor and measurement tools](../tools/atlas/README.md) for profiling and binary checks.

- **F8** opens or hides the panels. Closing the last one releases the overlay if no other work
  remains. Active edits and previews leave an indicator. Recording alone uses the window title.
  **F12** stops diagnostics at the next service boundary and restores the camera and settings.
- **File → Load level…** or **Ctrl+O** opens the current path. Choose a staged example, browse
  for a Foundry JSON file or paste a path. **Load** also reloads the current file. The game prepares
  the world in the background. A failed load leaves the current session running. A successful load
  keeps the window and starts a fresh session with the panels open.
- **Systems** opens individual panels and the engine metrics window. **View** offers HUD, reset
  layout, model inspection and the building coverage grid. Layout is per user and display scale.
  A narrow window combines the side panels as tabs. Overrides live only in the world session.
- **Pause** stops simulation while commands remain responsive. **Step** advances 1/120 s.
  Free camera uses WASD or arrows and Q/E zoom. The reference option retains the original
  camera rectangle and model visibility. The coverage grid always comes from the current view.
  Repeated clicks cycle through overlapping bounds. Model slots are local to the render view.
- **Profiler** shows CPU work in green, over-target columns in orange and measured GPU duration
  in blue. The vertical scale fits the visible CPU and measured GPU peaks with headroom. The gold
  line marks the frame budget. Click a frame to freeze the chart, then inspect its decisions. **Live** resumes
  display. The simulation keeps running. The console accepts commands such as `budget 4`,
  `pause 1`, `step`, `scale 0.5`, `occlusion 2` (force off), `occlusion 0` (auto),
  `reset-all` and `shutdown`. There is no shell interpreter.
- **Capture** arms the recorder, sets the sustained trigger, adds a marker or exports the
  current history immediately. A marker or spike keeps two more seconds within the bounded
  ring. Default triggers are three consecutive work samples over 1.5 times the target or one
  over twice the target. Each bank holds 3,600 frames and 8,192 emission events. Older rows
  roll out at high frame rates. A worker writes `capture.json`, `frames.csv` and `events.jsonl`
  under `atlas-captures/atlas-<timestamp>` in the working directory. Another export while writing
  returns Busy. Shutdown joins a pending write. Each export is a read-only history.
- Startup modes are `--atlas hud`, `--atlas panels`, `--atlas record`, `--atlas scenario`,
  `--atlas stress` and `--atlas rhizome`, which opens the RHIZOME window alone. Omit the option for dormant operation.

## Follow one grant

1. Use **Aether → Emitters**, select `furnace-burst`, seed 42, then **Centre** or **Spawn at
   pointer**. Each click in the world adds another instance. Press **Esc** or **Stop placing**
   to finish, then pick an instance by its bounds or its row. At 24 instances, **Clear ended**
   frees finished previews without interrupting loops. The same selection feeds
   **SOKRAT → Decisions**. A row links to the frame, and the tooltip gives the request,
   priority, limit, revision and both causes of lost births.
2. Enter `budget 4` in the profiler console. Click **Burst** to restart the selected effect.
   Open **Particles** to compare active particles, update count, submissions and births.
   The limit applies per Aether fixed tick across the preview group. Priority zero and
   non-thinnable effects are protected. The simulation still enforces its own hard capacity.
3. Change **sparks** and replay the burst. Hover a slider to compare the authored default
   with the effective value. **R** clears one edit. **Reload** reads the staged asset in
   `build/atlas/bin/assets/effects` and revalidates edits by parameter name, unit and limits.
   **Copy JSON Patch** copies a guarded diff of defaults for author review. Save permanent
   changes separately in [MichelsonMorley](../michelsonMorley/README.md).
4. **Stop emission** lets live particles expire. **Kill preview** also releases the handle.
   **Solo** isolates sprite and ribbon submissions and hides shared fog. The other instances
   continue simulating. The test wall interacts with the CPU medium and covers the image.
   **Reset Aether** removes parameter changes, solo, custom fog, lights and quality settings. **Reset SOKRAT** removes policy
   overrides. **F12** also clears previews and ends any stress test.

## RHIZOME

**Systems → RHIZOME** grows a tip, or a plant with side branches, over the surfaces of the level's buildings
([prkos::rhizome](../prkosEngine/rhizome/README.md)). Nothing of the game changes. Until **Enable** is pressed
nothing is computed; then a worker casts the level's buildings again and describes them as surfaces.

- **Plant**, then press on a building and drag the way it should grow. **Set goal** and press where it should
  get to. **Turn** and drag from the tip. **Esc** puts the tool away.
- **Pause**, **Step** (one tick of its clock) and **To next decision** look at it closely; **clock** lets its
  time pass faster. It stands still while the simulation does and goes on while the window is closed.
- **Keep as A, grow B** leaves the lines in amber and grows the next from the same place. A also keeps how it
  branched and what it preferred. B pauses once all its branches together are as long as those of A, and a table says
  of both how much lies on rear walls, frames, ribs and elsewhere, and how much over itself.
- **Surface preferences** in **Behaviour**: **Visible Wall Affinity** draws growth to rear walls, parapets, frames
  and ribs, **Surface Saturation** away from where the plant already lies. Neither closes a surface, and no preset
  changes them. A new experiment has 80 % and 60 %; a recipe that says nothing of them has 0 % and grows as it always
  did. When the plant has stopped the group says why, and **Reset to compare** grows it again beside the old lines.
  **The same with preferences** is the plant of the branching demonstration with both.
- **Branching** in **Behaviour** lets the stem put out side branches: **Enable Branching** and seven settings, the
  same whatever the preset. They hold from the next tick on, and nothing branches after the fact; **Reset** grows it
  again from the start. The main stem is green, its branches turquoise, theirs yellow, then orange and violet, and
  every tip that grows has a white dot. **Branching demonstration** plants one below the greenhouse's window.
- **Pick a branch**, or the arrows, in **Inspector** choose which tip it shows and which one **To next decision**
  follows. Only the main stem has a goal.
- **Behaviour** starts from a preset (`assets/rhizome/presets.json`). **Inspector** shows where the tip stands
  and every candidate of its last decision: what each pull said, whether it was tried, what it ran into.
  **Cost** shows the time of a tick, the work done and the memory held.
- **Show** draws, on the buildings and hidden by them: the line and its tip, borders that lead on (turquoise),
  are closed (red) or are glass, the triangles of joints, the surfaces of ribs, candidates and the planned way.
  **through walls** is for finding what is hidden.
- **Wall affinity** draws every surface from blue to orange by how well it shows, grey where the plant can not get to
  and red where a border is closed. **Saturation** draws the lines from white to magenta by how full their cells are,
  with **Wall affinity** as dots on them. **Inspector** shows both numbers for the tip and what they did to every
  candidate's score, **Cost** the cells in use.
- **platforms** draws the surfaces of the level's platforms in violet, their joints to walls, floors and the front
  in white and what is closed in red, and counts them. **NAV-04** among the tests grows from a wall over one.
- **planned way** draws the whole way from the tip to its goal, through every room it leads to: turquoise dashes,
  a pink dot wherever it crosses from one room to the next, and a yellow line and dot at what the tip heads for now.
  With a goal set, **Inspector** names the room the line began in, the one the goal is in and the one the tip is in,
  and says in words why a goal is not got to. **NAV-05** among the tests grows from one room to another.
- **Tests** runs any test, or a single case of it, beside the game and in scenes of its own: **Run the ten** are
  the ones that show that growth works. **B01** to **B05** are about side branches, **V1** to **V3**
  about preferences: V1 grows four plants of one length, each of which can be shown in the level. A case shows what was found against what was expected, its line from the
  front and from the side, and with **Show in the level** its line on the greenhouse. **Run with my rules** repeats
  a case with the sliders and the seed as they stand.

The same tests run without a window, one case or all, and return an error when one fails:

```sh
build/atlas/bin/rhizome-tests assets --main -j 4            # the ten
build/atlas/bin/rhizome-tests assets --run MOVE-09/lower-left -v
build/atlas/bin/rhizome-tests assets --list
```

For a picture or a measurement a recipe of `assets/rhizome/recipes` can be followed from the start; tests can be
named there as well (`--rhizome-look tests,MOVE-09/lower-left` or `tests,ten`), and so can a branch to look at
(`inspector,branch-7`). `compare` keeps what has grown as A and grows the same again with 80 % and 60 %, to its
length. `greenhouse-branching.json` is the plant of the demonstration:

```sh
build/atlas/bin/seed-and-sprocket assets/levels/examples/greenhouse.json --focus 56 -7.5 22 \
    --rhizome rhizome/recipes/greenhouse-left-arm.json --rhizome-seconds 30 \
    --atlas rhizome --rhizome-look plan,candidates,inspector
```

`atlas/rhizome/` holds scenes, experiments, presets and tests without a window: `library` makes the scenes S0 to
S5 and names their places, `reference` is the cast found without `prkos::rhizome` to hold lines against,
`tolerances` says how far off is allowed and why, `cover` measures what the lines of a plant lie on, `plannedWay` names the rooms a way leads through and why there is
none, `tests/` are the tests themselves, listed by `catalog`.
`rhizomeLines` makes what the renderer draws of them (`prkos/render/surfaceLines.hpp`); `rhizomeConsole`,
`rhizomePanel` and `rhizomeTestsTab` are the tool.

## Fog and lights

Open **Aether → Fog & lights** to set the base density and colour even with no emitters.
Positive gradients make the fog thicker below the reference height. **Use view centre** sets
that height. **Smoke** adjusts the contribution of particle smoke. **Reset fog** leaves lights intact.

Use **Add at pointer** and click in the world, or **Add at centre**. Pick a light by number,
drag its coordinates or move it with the pointer. Adjust strength, surface reach, colour and
the source radius in Aether. A wider source softens shadows. Remove it with **Remove light**.
Up to four point lights illuminate the scene and scatter through the fog. Preview lights take
priority over game lanterns within the renderer's four-light limit. Edits live only in this world.

## Shadows and quality

Set some fog and add a light, then open **Aether → Quality**. **Shadows** controls Aether's
light mask in the fog. **Level geometry** includes the ground and buildings from the play plane.
For a simple comparison, place a test wall in **Debug** between a light and the fog.
**Opacity** changes how much light obstacles block, **Thin walls** preserves small blockers
when reducing the mask, and **Edge sharpness** controls light filtering near silhouettes.
**Sigma plane** sets extinction along the plane. **Scatter gain** changes the light visible in fog.
These controls leave the game's surface shadows alone.

**Automatic** chooses local rays for up to four compatible disc lights. **Local rays** requests
that method explicitly and reports a fallback when a scene needs R-HRC, for example when a spark
adds emission. **R-HRC** always requests the full transfer. Simple opaque boxes in uniform fog may
use per-pixel evaluation. **Current frame** shows the actual method and world counts.
**Animated casters**, **Vegetation** and **Sun and moon** control their contributions to the fog.
The Low to Ultra profiles and steps 0 to 6 feed Aether's target planner and particle simulation.
Step 6 leaves ambient fog. **Light grid cap** limits lighting, **Effect resolution** sizes the
particles, rays and fog image (**Window** draws every pixel), and **Smoke and flow** sets the reference resolution for density and velocity before profile
scaling. **Match effects** follows the image size. Check the actual field dimensions in **Current frame**.
The memory budget can reduce the light grid. Changing just the light grid leaves smoke history
intact. **Reset quality** preserves the fog and lamps.

**Fog edges** changes the final cut against terrain, holes and building walls independently of
**Effect resolution** and the light grid. **Adaptive** stores detailed coverage near edges only and
shows the detailed tile count and texture size. **Native** stores the full coverage grid.
**SDF** samples a smaller signed distance field and may lose very thin features. **Low** clips
on the optical grid. The displayed bytes cover the mask and page table outside the transfer
budget. The game reuses them while the camera remains inside the cached area.

## Stress

In **Aether → Stress**, set each effect's count per group. Zero leaves it out. Both start buttons
launch the full group on the same simulation tick after GPU preparation. The isolated pool uses
the preview fog, lights, test wall and quality, seed 42 plus instance index and up to four stages
of 1.5 simulation seconds. Stages run
one, two, four and eight groups, limited to whole groups that fit the authored particle maxima,
24 instances and 2,048 particles. Capacity trouble, a frame over 250 ms, a 15 s deadline or
Stop ends the test. The original preview pool is restored. Hold quality isolates the
governor. AUTO follows the launch settings, so use `--target-fps 60` for a bounded AUTO run.

```sh
PRKOS_ATLAS_CAPTURE=1 build/atlas/bin/seed-and-sprocket --hidden --demo --atlas scenario --frames 78 --size 1920 1080
build/atlas/bin/seed-and-sprocket --hidden --demo --atlas stress --frames 400 --size 1920 1080
build/atlas/bin/seed-and-sprocket assets/levels/examples/set-in-rock.json --occlusion on --atlas panels
```

## Integration map

Paths are relative to the repository root. Game and rendering currently run on the same thread.
The main thread owns the UI, snapshots and command queue. The recorder transfers a frozen bank
to its writer. The optional bridge uses a bounded single-producer, single-consumer mailbox.

| Function | File and symbol | Owner thread | Read or write boundary | Source metric or identity | Additional cost | Status |
| --- | --- | --- | --- | --- | --- | --- |
| World and input | `seedAndSprocket/game/game.cpp` Game::handleEvents, Game::runWorld | game | events, before fixed ticks | session.fixedSteps, render frame, world epoch | key ownership, bounded queue when awake | Available |
| Simulation and flight | `seedAndSprocket/game/game.cpp` Game::simulate, Game::runSession | game | before drawing | fixed time, camera, elapsed time | saved camera when flying | Available |
| Composition | `toolkit/src/uiContext.cpp` UiContext::begin, finish and `atlas/runtime.cpp` Runtime::draw | game | after scene and glows, before present | ImGui draw data, display scale | one UI frame when visible | Available |
| Quality | `seedAndSprocket/game/quality.cpp` Quality::follow and `game.cpp` Game::followLoad | game | after work and present, before limiter | p95, reason, old and new detail | copy transitions only | Available |
| Building visibility | `prkosEngine/render/src/painterlyRenderer.cpp` drawBuildings and `prkosEngine/sokrat/include/prkos/sokrat/occlusion.hpp` OcclusionMask::inspect | game | colour pass | candidates, hits, rejections, test time | proof grid up to 160 × 96 bytes on request | Available |
| Model selection | `prkosEngine/render/src/painterlyRenderer.cpp` placeModels | game | after projection, before submission | bounds, depth, colour and caster flags | copy up to 64 models when inspecting | Available |
| Effect definitions | `prkosEngine/aether/src/library.cpp` EffectLibrary::stage, commit | game | first opening and explicit reload | definition ID, schema | parsing and texture invalidation on change | Available |
| Budget and births | `prkosEngine/aether/src/system.cpp` EffectSystem::emit and `prkosEngine/sokrat/include/prkos/sokrat/emission.hpp` EmissionBudget::request | game | before allocation, then after birth | FX tick, request, handle generation, protected or limited grant, capacity loss | one decision per batch in preview | Available |
| Effect outputs | `prkosEngine/render/src/atmosphere.cpp` Atmosphere::draw and `prkosEngine/aether/src/system.cpp` EffectSystem::finishFrame | game | after CPU stepping | sprites, trails, density, submitted count | GPU textures and Aether's planned grids | Available |
| System counters | `atlas/metrics.hpp` metrics, `atlas/runtime.cpp` Runtime::draw | game | 8 Hz snapshots, camera each frame | scene, vegetation, lights, actors, renderer | numeric copy and panel read | Available |
| GPU duration | `tools/atlas/timer.cpp` collect and `atlas/runtime.cpp` State::pollGpu | render | delayed, no wait | device period, original frame and world | opt-in pool of 128 timestamp pairs | Available on supported Vulkan iGPU |
| Export | `atlas/recorder.cpp` Recorder::save | writer | bank swap | monotonic ns, ms, counts, revisions | two fixed banks and buffered file I/O | Available |
| Backend allocations, GPU passes, residency | `toolkit/src/uiContext.cpp` UiContext::finish and SDL graphics device | render | driver submission | logical draw bytes only | backend hooks needed | Needs instrumentation |
| Independent terrain masks and lighting parity | `prkosEngine/render/src/painterlyRenderer.cpp` drawBuildings | render | transient pass | no retained terrain debug texture | pass-local capture needed | Needs instrumentation |
| GPU particles, per-body time and audio | `atlas/metrics.hpp` metrics, `prkosEngine/aether/src/system.cpp` EffectSystem::step | game | none | N/A | none | Unsupported |

The CPU work signal includes UI and present, so the quality governor can react to inspection.
A hold excludes samples until release. A colour override leaves frustum and shadow rules intact.
One frame can contain zero or several FX ticks. Each request is unique within a world and
preview session. Submission counts do not measure pixel visibility. Aether draws sprites,
ribbons and fog into a shared floating-point layer before the painter draws foreground grass.
Pipeline preparation runs on a worker. The workbench owns full HDR display and bloom.
GPU query spans are aggregates. No duration is attributed to a single emitter.
