# Architecture

The workspace holds six products. Each one only knows what is below it.

```
┌──────────────────┐  ┌───────────────────┐  ┌───────────────────────┐
│ foundry/         │  │ puppetworks/      │  │ seedAndSprocket/      │
│ level editor:    │  │ character         │  │ the game: its rules   │
│ "paint" walkable │  │ workbench: try    │─▶│ of play (play/), what │
│ surfaces and     │  │ and tune movement │  │ shows them (stage/)   │
│ buildings        │  │ and animation     │  │ and the program       │
└────────┬─────────┘  └─────────┬─────────┘  └───────────┬───────────┘
         │   toolkit/ (shared   │                        │
         │   UI of the tools)   │      level files       │
         ▼                      ▼ (assets/levels/*.json) ▼
┌─────────────────────────────────────────────────────────────────────┐
│ prkosEngine/                                                        │
│ reusable engine: maths, collision, motion and animation, input,     │
│ models and skins, procedural generation, level format, rendering    │
└─────────────────────────────────────────────────────────────────────┘
```

- **Prkos Engine** knows nothing about Foundry or Seed & Sprocket. Another game can link it as it is.
- **Foundry** is an application around the engine. It contains *no generators*: when the designer
  draws a walkable line or the outline of a building, Foundry stores that stroke in the level
  document and asks the engine to generate everything else.
- **Seed & Sprocket** loads the same level documents, runs the same generators and adds gameplay.
- **Puppetworks** is the workbench for characters. It links the game's play rules and shows them;
  it adds none.
- **MichelsonMorley** (`michelsonMorley/`, not drawn above: it stands on the engine and the toolkit
  like Foundry) is the workbench of Aether effects. It edits the effect files the engine's `aether`
  module loads and runs them on that module; it holds none of its rules.

- **Nursery** edits flowers and previews vegetation with the engine and toolkit.

Foundry and the game never include each other; nothing includes Puppetworks, MichelsonMorley or Nursery. What
all need lives in the engine, and what only the tools need (Dear ImGui and widgets) in `toolkit/`.

The opt-in [ATLAS development console](../atlas/README.md) lives in a separate module.
Only its UI target links the toolkit. The game passes frame data through a UI-independent
interface. The engine exposes optional numeric observers and never imports the console.
The shipping preset removes the integration.

## One idea carries the whole design

> A level file contains only what a person decided. Everything else is computed from it by pure,
> deterministic functions, and can be recomputed anywhere, at any time.

Consequences:

- Level files are small, diff-able JSON and survive changes of the generators.
- The editor and the game cannot disagree about what a level looks like: they call the same code.
- Generation can run on worker threads and be cached, because it has no hidden inputs.
- Tests can compare complete generator output byte for byte (golden snapshots).

```
 authored                    derived (never saved)
┌───────────────┐  generate  ┌────────────────────┐  prepare  ┌───────────────┐  draw
│ LevelDocument │ ─────────▶ │ buildings, terrain │ ────────▶ │ scene: meshes │ ─────▶ GPU
│ (level/)      │  procgen/  │ description,       │ runtime/  │ and baked     │ render/
│               │            │ collision, walks   │           │ tiles         │
└───────────────┘            └────────────────────┘           └───────────────┘
   per edit                     per edit, cached                per edit, cached   per frame
```

Only the last arrow runs every frame, and it does no generation: it draws what was prepared.

## Prkos Engine layers

Each layer is a folder with the same shape — `include/prkos/<layer>/` for public headers, `src/` for
everything else, a `CMakeLists.txt` and a `README.md` — and becomes a static library
`prkos::<layer>`. A layer may include only the layers listed for it; `tools/checkLayers.py` enforces
the table below on every test run.

| Layer | Folder | What it is | May use | SDL |
| --- | --- | --- | --- | --- |
| buildInfo | `buildInfo/` | the engine's version and the number of every component, from git; linked by programs only | — | no |
| core | `core/` | identifiers, deterministic seeds | — | no |
| math | `math/` | vectors, quaternions, easing, springs, two-bone reach, unit curves, the oblique projection | — | no |
| settings | `settings/` | files of numbers and switches a designer sets: read by their names, checked, written back | — | no |
| collision | `collision/` | where the world is solid: solid queries, surface probes, the occupancy map | math | no |
| rig | `motion/rig/` | skeletons: bones, joint limits, forward kinematics, inverse kinematics | math | no |
| biped | `motion/biped/` | a two-legged body and its motion generators: idle, gait, flight, landing, wall, slide, roll, climb, swing, look, style | math, collision, rig | no |
| crawler | `motion/crawler/` | a four-legged walking machine that clings to surfaces | math, collision | no |
| platformer | `motion/platformer/` | a character's body physics from editable curves: running, jumping, walls, slopes | math, collision | no |
| animator | `motion/animator/` | picks and joins a biped's generators from its platformer body, in fixed steps | math, collision, rig, biped, platformer | no |
| layers | `motion/layers/` | a biped's pose put together from layers, each with a driver of its own, and the file a designer sets them in | math, settings, collision, rig, biped, platformer, animator | no |
| profile | `motion/profile/` | what a character can do, measured, as a file from the workbench to the level editor | nothing | no |
| ballistics | `motion/ballistics/` | thrown and struck things: flight, bounces, rolling, predicted paths | math, collision, schrodinger | no |
| schrodinger | `schrodinger/` | physics: round bodies in steps, contacts with the level and one another, the laws of impact | math, collision | no |
| strike | `strike/` | a swept striker against round and capsule targets | math | no |
| input | `input/` | actions, bindings and device states: nothing reads keys directly | — | no |
| model | `model/` | skinned 3D models and the GLB loader | math | no |
| vegetation | `procgen/vegetation/` | flower traits, assemblies, habitat resolution, geometry and joint animation | core, math, construction | no |
| construction | `procgen/construction/` | shared surfaces, materials and projected geometry | math, model | no |
| figures | `procgen/figures/` | generated character models including the batter, her bat, the Crawler and a seed | construction, math, model, rig, biped, crawler | no |
| bipedShell | `procgen/bipedShell/` | editable sections fitted to a biped in its bind pose | construction, math, model, rig, biped | no |
| character | `character/` | a body and a skin together: models that follow a pose, skins on disk | math, collision, model, rig, biped, crawler, figures, bipedShell | no |
| geometry | `geometry/` | metric points, curves, polygons, camera maths | core | no |
| terrain | `procgen/terrain/` | rock terrain from walkable curves: geometry, collision, walk lines | — (standard library only) | no |
| terrainPaint | `procgen/terrainPaint/` | turns a terrain into painted image tiles on the CPU | terrain | no |
| buildings | `procgen/buildings/` | buildings cast in one piece from drawn rectangles, and drawn in depth | core, geometry | no |
| terrainContact | `procgen/terrainContact/` | what buildings set into the rock leave on it and on themselves: traces, broken rock, heaps, stones | core, geometry, terrain, buildings | no |
| interiors | `procgen/interiors/` | what stands inside finished buildings, by rules: so far their lights | core, geometry, buildings | no |
| lightFixtures | `procgen/lightFixtures/` | lamps cast into rooms: blown glass held by branches that grow out of the walls | core, geometry, buildings | no |
| playground | `procgen/playground/` | test levels laid out in shares of what a character was measured to do | core, geometry, profile, buildings | no |
| rhizome | `rhizome/` | surfaces of buildings something can grow over, the ways between them, and a tip or a plant with branches that grows along them | core, math, geometry, buildings | no |
| warren | `procgen/warren/` | levels of buildings grown room by room, over and under the ground, for one character's jumps | core, geometry, profile, buildings | no |
| level | `level/` | the level document (load, save, validate) and what is generated from it | core, geometry, terrain, buildings, interiors, lightFixtures, profile, playground, warren | no |
| sokrat | `sokrat/` | decides what of a large scene is prepared when, and what stands in while it is late | core, geometry | no |
| backdrops | `procgen/backdrops/` | pictures of what lies far behind a level: stars, nebula, galaxy, clouds, mountains | — | no |
| aether | `aether/` | particles, fog, world masks and light transfer (R-HRC and local rays), the backdrop with its parallax, GPU plans and CPU reference | core, math, geometry, schrodinger, backdrops | no |
| render | `render/` | GPU renderer: terrain tiles, buildings, 3D models, shared atmosphere and Aether passes | vegetation, sokrat, aether, terrain, terrainPaint, buildings, terrainContact, model (and math), geometry, core | yes |
| runtime | `runtime/` | glue: from a generated level to a drawable scene | level, render and what they use | no |
| platform | `platform/` | window, GPU device, input devices, asset folder (thin SDL wrappers) | core, geometry, input | yes |

Reading the table from the top gives the build order. Three rules explain its shape:

1. **Everything above `render` is head-less.** Generators, the level format and all editing logic
   run without a window, so they are unit-tested in milliseconds and usable from tools and servers.
2. **Generators do not know the level format, and the level format does not know the GPU.** The
   `runtime` layer is the only place where the two meet.
3. **Third-party libraries stay behind one layer.** SDL appears only in `platform` and `render`;
   JSON only in `.cpp` files, never in a public header.

`prkos::engine` links all layers at once for programs that want everything.

### Units and coordinates

- World coordinates are **metres**, `x` to the right, **`y` downwards** (`prkos::WorldPoint`).
- Pixels exist only in `prkos::PixelPoint` and `prkos::Viewport`; `prkos::Camera` converts.
- The terrain generator works in its own *terrain units* (about 24 per metre, `y` down as well). The
  level's `terrain` block states the scale and origin, and the `level` layer converts at that
  boundary, so nothing outside `procgen/terrain*` ever sees terrain units.
- The motion modules (`motion/*`, `collision`, `strike`) work in *game units*: 1 unit = 4 cm, 25 per
  metre, `y` down, body dimensions in centimetres. They came from a prototype recorded in those
  units; the caller converts (`platformer::unitsPerMetre`), and a skin's pose comes out in metres.

### Determinism

Layers marked `DETERMINISTIC` in their `CMakeLists.txt` are compiled without floating-point
contraction and avoid everything whose result depends on the platform (the C library's
trigonometric functions, unordered containers, uninitialised memory, thread timing). The terrain
layer goes further: its output is the same bit for bit on every platform, pinned by fixtures; its
`DETERMINISM.md` explains how.

### Threads

- The **main thread** owns the window, the GPU device and every `render` object.
- **Worker threads** run generation and terrain tile painting. They receive immutable inputs and
  hand back finished values; the main thread polls and uploads.
- Generator functions are re-entrant: they keep no state between calls.

## Foundry

```
foundry/
  app/        main(): command line, window, frame loop
  editor/     the level editor: workspace, tools (terrainTool.cpp), camera and minimap
              (navigation.cpp), inspector panels, menus, shortcuts
  view/       drawing of level content on the canvas
  ui/         Foundry's own widgets (shared ones are in toolkit/)
  graphics/   Foundry's own 2D drawing helpers
  editing/    edit session: document + undo history + commands      ← head-less, unit-tested
              rules of the Terrain and Building tools and their background workers
  tests/      head-less tests, and one interface test that drives the real window
```

`editing/` is the core: it applies commands to a `LevelDocument`, keeps the undo history and asks the
engine to regenerate. It includes neither SDL nor ImGui, which is why the editor's behaviour is
tested without opening a window. Everything else is presentation and may be reworked freely without
touching it. `editor/`, `view/`, `ui/` and `graphics/` build into the `foundry_editor` library, so the
interface test links the same editor as the program. `foundry/README.md` walks through a frame.

Dear ImGui is linked by the tools only (Foundry, Puppetworks, MichelsonMorley and Nursery, through `toolkit/`).

## Seed & Sprocket

```
seedAndSprocket/
  app/        main(): options, error reporting
  play/       the rules of play: courses, batters, Crawlers, seed kinds, strikeable things,
              the batting help, controls, sessions of any number of players   ← head-less, unit-tested
  puppetMaster/  what characters can do, measured or read off the tunings   ← head-less, unit-tested
  enemies/    what lives in a level besides the characters, and what a bat does to it  ← head-less, unit-tested
  practice/   what --practice adds to a session: enemies, slow motion, sliders     ← head-less, unit-tested
  arena/      a loaded level as the arena a session plays in                   ← head-less, unit-tested
  director/   the camera: play in layers, the free flight, staged shots        ← head-less, unit-tested
  stage/      what shows a session: skins, models, the instances of a frame
  game/       the program: world loading, fixed-step loop, drawing
  tests/      play against recordings of the prototype, rules, the arena
```

The loop simulates at a fixed 120 Hz and interpolates for display, so game speed never depends on
frame rate. `play/` knows no window and no renderer: it is stepped with input frames
(`prkos::input`) and says what happened, so the game, Puppetworks and the tests run the same rules
and a session replays exactly. A seed kind is data (`assets/seeds/kinds.json`), anything can be made
strikeable, and a player is a character plus a control source. `play/` keeps the motion modules'
game units and converts at its boundary; `arena/` rasterises a level's ground once at load.
Anything a second game would also want goes into the engine.

## Puppetworks and the toolkit

```
puppetworks/
  app/        main(): options, window, pages
  workbench/  the state and logic of every page: course editing, charts, the reaction test,
              the shared tuning                                                ← head-less, unit-tested
  pages/      Course (the playground), Rig (the rig viewer), Curves (movement graphs)
  view/       drawing: the models of a session through the renderer, overlays
  tests/      workbench tests and interface smoke tests
toolkit/      Dear ImGui lifetime, numeric input, the graph editor, parameter panels
```

Puppetworks runs the game's `play` library on a course that can be edited while playing, shows every
tuning as a slider or a graph (the tables come from the modules themselves, so a new number appears
without UI code) and views a rig pose by pose. It has no rules of its own: what is tuned there is
what the game plays. `toolkit/` is shared with Foundry; its logic (`prkos_toolkit_core`) is
head-less and tested.

## MichelsonMorley

```
michelsonMorley/
  studio/     documents, saving and reloading, the catalog, preview scenes, obstacles and masks, the
              clock, the preview run on Aether, profiles, comparisons, measurements   ← head-less, unit-tested
  view/       pictures decoded for Aether, preview images on the window
  panels/     one file per panel or bar, one per workspace (Effect, Scene, Lighting, Performance)
  app/        main(): options, the window and its frame loop, the workbench that wires the studio
  tests/      studio tests and interface smoke tests
```

It edits `assets/effects/*.json` as text, so a change keeps every other byte of the file, and plays them
on `prkos::aether` (its library, simulation, planner and CPU reference of the light transport) in
preview scenes of its own (`assets/michelsonMorley/`). The preview is drawn by the CPU reference or by
Aether's GPU passes (`prkos::render::AetherGpu`, on a device of its own, with fence times); 3D shadows and
the game's renderer are not connected, and the window says so where they would be. `michelson-morley
--gpu-report <folder>` writes a performance page of both renderers over the preview scenes.
`michelsonMorley/README.md` lists what it reads and what it does not show.

## Nursery

[Nursery](../nursery/README.md) uses the engine's vegetation generator, the plant and field passes
in `render` and the shared toolkit. Its `studio` keeps four headless experiments. The panels edit
parameters. The field view sends immutable inputs to a worker and uploads the result on the video
thread. Species descriptions live in `assets/vegetation`. The engine owns the derived library format,
spatial index, surface sampling and choice of representation.
Foundry and the game use `runtime/vegetationScene.hpp` for the same planting on walkable rock
with building cuts. The level stores the planting policy. Preview visibility belongs to Foundry.
For assembly files, the vegetation generator prepares the rig and two projections once per species.
The level renderer selects visible roots, skips their projected instances when drawing them in 3D,
and composites one model batch onto the field texture. The workbench and both level views share
`render/flowerModel.hpp`, the surface map cache and the organ motion code.

## Assets

All media lives in `assets/`; code never embeds it.

```
assets/
  levels/       level documents (examples/ is what the programs offer by default)
  materials/    the buildings' ceramic and the terrain material packs
  characters/   characters' skins: <character>/skins/<skin>/ with a model or a generator's name
  items/        skins of things characters hold (the bat)
  seeds/        seed kinds (data)
  courses/      Puppetworks' test courses
  movement/     the default movement: the batter's tuning, animation and measures, as Puppetworks exports them,
                and the former ones in backups/
  effects/      Aether effects and their pictures
  rhizome/      behaviours of a growing tip and experiments with it, for ATLAS (prkosEngine/rhizome)
  lighting/     how the insides of buildings are lit, by rules (prkosEngine/procgen/interiors)
  michelsonMorley/  MichelsonMorley's preview scenes, quality profiles and templates
  licenses/     licence texts of bundled third-party material
  history/      screenshots and studies of earlier phases          (not shipped)
```

The build copies what the programs need into `build/<preset>/bin/assets/` with the same relative
paths, so a packaged game is simply the `bin/` folder. Only `movement/` is a link to the repository's folder (a copy in
a Windows build): it is written too, so that an export outlives the build and every build plays by it.
