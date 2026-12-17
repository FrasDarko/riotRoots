# Architecture

The workspace holds three products. Each one only knows the ones below it.

```
┌──────────────────────┐   ┌──────────────────────┐
│ foundry/             │   │ riotRoots/           │
│ level editor         │   │ the game             │
│ "paint" walkable     │   │ plays levels made    │
│ surfaces & buildings │   │ in Foundry           │
└──────────┬───────────┘   └──────────┬───────────┘
           │        level files       │
           │  (assets/levels/*.json)  │
           ▼                          ▼
┌─────────────────────────────────────────────────┐
│ riotEngine/                                     │
│ reusable engine: geometry, procedural           │
│ generation, level format, rendering, platform   │
└─────────────────────────────────────────────────┘
```

- **Riot Engine** knows nothing about Foundry or Riot Roots. Another game can link it as it is.
- **Foundry** is an application around the engine. It contains *no generators*: when the designer
  draws a walkable line or the outline of a building, Foundry stores that stroke in the level
  document and asks the engine to generate everything else.
- **Riot Roots** loads the same level documents, runs the same generators and adds gameplay.

Foundry and the game never include each other. What both need lives in the engine.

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
│ LevelDocument │ ─────────▶ │ islands, terrain   │ ────────▶ │ scene: meshes │ ─────▶ GPU
│ (level/)      │  procgen/  │ description,       │ runtime/  │ and baked     │ render/
│               │            │ collision, walks   │           │ tiles         │
└───────────────┘            └────────────────────┘           └───────────────┘
   per edit                     per edit, cached                per edit, cached   per frame
```

Only the last arrow runs every frame, and it does no generation: it draws what was prepared.

## Riot Engine layers

Each layer is a folder with the same shape — `include/riot/<layer>/` for public headers, `src/` for
everything else, a `CMakeLists.txt` and a `README.md` — and becomes a static library
`riot::<layer>`. A layer may include only the layers listed for it; `tools/checkLayers.py` enforces
the table below on every test run.

| Layer | Folder | What it is | May use | SDL |
| --- | --- | --- | --- | --- |
| core | `core/` | identifiers, deterministic seeds, build information | — | no |
| geometry | `geometry/` | metric points, curves, polygons, camera maths | core | no |
| structure | `procgen/structure/` | organic load-bearing castings | core, geometry | no |
| terrain | `procgen/terrain/` | rock terrain from walkable curves: geometry, collision, walk lines | — (standard library only) | no |
| terrainPaint | `procgen/terrainPaint/` | turns a terrain into painted image tiles on the CPU | terrain | no |
| architecture | `procgen/architecture/` | buildings: rooms, walls, roofs, openings | core, geometry, structure | no |
| buildings | `procgen/buildings/` | buildings cast in one piece from drawn rectangles, and drawn in depth | core, geometry | no |
| level | `level/` | the level document (load, save, validate) and what is generated from it | all of the above except terrainPaint | no |
| render | `render/` | GPU renderer: meshes, materials, terrain tiles | all `procgen` layers, geometry, core | yes |
| runtime | `runtime/` | glue: from a generated level to a drawable scene | level, render and what they use | no |
| platform | `platform/` | window, GPU device, asset folder (thin SDL wrappers) | core, geometry | yes |

Reading the table from the top gives the build order. Three rules explain its shape:

1. **Everything above `render` is head-less.** Generators, the level format and all editing logic
   run without a window, so they are unit-tested in milliseconds and usable from tools and servers.
2. **Generators do not know the level format, and the level format does not know the GPU.** The
   `runtime` layer is the only place where the two meet.
3. **Third-party libraries stay behind one layer.** SDL appears only in `platform` and `render`;
   JSON only in `.cpp` files, never in a public header.

`riot::engine` links all layers at once for programs that want everything.

### Units and coordinates

- World coordinates are **metres**, `x` to the right, **`y` downwards** (`riot::WorldPoint`).
- Pixels exist only in `riot::PixelPoint` and `riot::Viewport`; `riot::Camera` converts.
- The terrain generator works in its own *terrain units* (about 24 per metre, `y` down as well). The
  level's `terrain` block states the scale and origin, and the `level` layer converts at that
  boundary, so nothing outside `procgen/terrain*` ever sees terrain units.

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
  ui/         reusable widgets on top of Dear ImGui
  graphics/   Foundry's own 2D drawing helpers
  labs/       inspection views of single generators (organic castings)
  editing/    edit session: document + undo history + commands      ← head-less, unit-tested
              terrain line rules and the background terrain worker
  shaders/    editor-only shaders
  tests/      head-less tests, and one interface test that drives the real window
```

`editing/` is the core: it applies commands to a `LevelDocument`, keeps the undo history and asks the
engine to regenerate. It includes neither SDL nor ImGui, which is why the editor's behaviour is
tested without opening a window. Everything else is presentation and may be reworked freely without
touching it. `editor/`, `view/`, `ui/` and `graphics/` build into the `foundry_editor` library, so the
interface test links the same editor as the program. `foundry/README.md` walks through a frame.

Dear ImGui is linked by Foundry only.

## Riot Roots

```
riotRoots/
  app/        main(): options, error reporting
  game/       the game: world loading, camera, fixed-step loop
```

The loop simulates at a fixed 120 Hz and interpolates for display, so game speed never depends on
frame rate. Game-specific rules (player, enemies, progression) are added under `game/`; anything a
second game would also want goes into the engine.

## Assets

All media lives in `assets/`; code never embeds it.

```
assets/
  levels/       level documents (examples/ is what the programs offer by default)
  materials/    material catalog, texture maps, terrain material packs
  sprites/      small fixed images
  licenses/     licence texts of bundled third-party material
  source/       source art that the shipped media was made from   (not shipped)
  history/      screenshots and studies of earlier phases          (not shipped)
```

The build copies what the programs need into `build/<preset>/bin/assets/` with the same relative
paths, so a packaged game is simply the `bin/` folder.
