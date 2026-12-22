# Seed & Sprocket

A 2D action platformer, the engine it runs on, the editor its levels are made in, and the workbench its
characters are tuned in.

| Folder | What it is |
| --- | --- |
| [prkosEngine/](prkosEngine/) | **Prkos Engine** — a reusable C++20 engine: geometry, procedural generation of terrain and buildings, the level format, rendering and platform access. It does not know this game. |
| [foundry/](foundry/) | **Foundry** — the level editor. The designer draws the terrain's curves and rough building shapes; the engine generates rock, buildings and detail from them. |
| [seedAndSprocket/](seedAndSprocket/) | **Seed & Sprocket** — the game, built on the engine, playing levels saved by Foundry. |
| [puppetworks/](puppetworks/) | **Puppetworks** — the character workbench: every movement and animation on a test course that can be edited, graphs and sliders for every parameter, a rig viewer. |
| [nursery/](nursery/) | **Nursery** — procedural flowers, habitat comparison and a meadow with grass, moss and wind. |
| [toolkit/](toolkit/) | What the desktop tools share: the Dear ImGui lifetime, a graph editor, parameter panels. |
| [assets/](assets/) | All media: levels, materials, characters' skins, courses, seed kinds, licences. |
| [docs/](docs/) | Architecture, workflow, standards, performance. |
| [tools/](tools/) | Developer scripts: layering and link checks. |

## Build and run

Linux, with CMake ≥ 3.25, Ninja, a C++20 compiler, SDL3 ≥ 3.4 and `glslangValidator` installed:

```sh
cmake --workflow --preset check      # configure, build and test
build/release/bin/foundry            # the editor
build/release/bin/seed-and-sprocket  # the game
build/release/bin/puppetworks        # the character workbench
build/release/bin/nursery             # the plant workbench
```

Windows x64 binaries are cross-compiled on Linux:

```sh
cmake --preset windows && cmake --build --preset windows     # → build/windows/bin/*.exe
```

Details, options and troubleshooting: [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).

## Find your way

- What is being worked on right now → [STATUS.md](STATUS.md)
- How the pieces fit and why → [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- How to add a module, a test, an asset, or start another game on the engine →
  [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)
- How code must be written and commented → [docs/CODING-STANDARDS.md](docs/CODING-STANDARDS.md)
- Speed budgets and how to measure → [docs/PERFORMANCE.md](docs/PERFORMANCE.md)
- Using the editor → [foundry/GUIDE.md](foundry/GUIDE.md)
- Each engine layer has its own `README.md` with a usage example, starting at
  [prkosEngine/README.md](prkosEngine/README.md).
- Reports and studies from earlier phases → [docs/history/](docs/history/) (frozen)
