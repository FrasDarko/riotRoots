# Development workflow

How to build, run, test and change this workspace. For what the code is, read
[ARCHITECTURE.md](ARCHITECTURE.md); for how it should look, [CODING-STANDARDS.md](CODING-STANDARDS.md).

## The short version

```sh
cmake --workflow --preset check      # configure + build + run every test (optimised build)
build/release/bin/foundry            # the level editor
build/release/bin/seed-and-sprocket  # the game
build/release/bin/puppetworks        # the character workbench
build/release/bin/michelson-morley   # the workbench of Aether effects
build/release/bin/nursery             # the plant workbench
```

If that command is green, the change is good to commit. Everything else on this page is detail.

## One-time setup

Linux is the development platform. You need:

| Tool | Why | Notes |
| --- | --- | --- |
| CMake ≥ 3.25, Ninja | build | presets pick Ninja |
| GCC or Clang with C++20 | compiler | warnings are errors in every preset |
| SDL3 ≥ 3.4 (development package) | window, input, GPU | Windows builds download the official SDK instead |
| `glslangValidator` | compiles shaders at build time | package `glslang-tools` |
| Python 3 | layer and link checks | no extra packages |
| nlohmann_json ≥ 3.10 | file formats | downloaded when the system has none |
| clang-format, clang-tidy | formatting and naming checks | optional; targets appear when found |
| MinGW-w64 (`x86_64-w64-mingw32-g++`) | Windows build | optional |

Dear ImGui (used by the tools and the optional ATLAS overlay) is downloaded on first configure and verified by hash. To build
offline, unpack v1.91.9b into `.local/imgui-1.91.9b` or pass `-DPRKOS_IMGUI_DIR=<path>`.

Nothing is installed system-wide by the build, and no third-party source or binary is committed.

## Presets

Every preset builds into `build/<preset>/`, puts executables into `build/<preset>/bin/` and stages the
media they need into `build/<preset>/bin/assets/`.

| Preset | Use it for | Build type |
| --- | --- | --- |
| `release` | everyday work and measurements | `RelWithDebInfo` |
| `atlas` | [in-game diagnostics](../atlas/README.md) and acceptance tests | `RelWithDebInfo` |
| `debug` | stepping in a debugger, assertions | `Debug` |
| `asan` | hunting memory and undefined-behaviour bugs | `Debug` + AddressSanitizer + UBSan |
| `shipping` | what players get | `Release` + link-time optimisation |
| `windows` | Windows x64 binaries, cross-compiled on Linux | `Release`, MinGW-w64 |

```sh
cmake --preset debug && cmake --build --preset debug && ctest --preset debug
cmake --workflow --preset check-debug          # the same three steps in one command
cmake --preset windows && cmake --build --preset windows      # produces .exe files + SDL3.dll
```

Options (all `-D<name>=ON|OFF` at configure time):

| Option | Default | Meaning |
| --- | --- | --- |
| `PRKOS_ATLAS` | OFF | build the optional in-game console |
| `PRKOS_ATLAS_DEEP` | OFF | enable time-limited visual diagnostics and optional Vulkan timestamps |
| `PRKOS_ATLAS_BRIDGE` | OFF | enable opt-in local snapshot export |
| `PRKOS_SHIPPING` | OFF | exclude ATLAS and its instrumentation |
| `PRKOS_BUILD_FOUNDRY` | ON | build the editor |
| `PRKOS_BUILD_GAME` | ON | build the game |
| `PRKOS_BUILD_NURSERY` | ON | build the plant workbench |
| `PRKOS_BUILD_PROBES` | ON | build interactive GPU measurement tools |
| `PRKOS_WARNINGS_AS_ERRORS` | OFF (ON in presets) | fail on any first-party warning |
| `PRKOS_ENABLE_LTO` | OFF (ON in `shipping`) | link-time optimisation |

## Tests

```sh
ctest --preset release                       # everything
ctest --preset release -R engine.terrain     # one area (regular expression on the test name)
ctest --preset release -R engine.snapshot --output-on-failure
```

Test names say which module they guard: `engine.<module>.<what>`, `foundry.<what>`,
`seed-and-sprocket.<what>` and `workspace.<what>` for rules about the repository itself.

Three kinds of test carry most of the weight:

- **Golden snapshots** (`engine.snapshot`). The procedural generators are deterministic, so their
  complete output for a set of levels is stored in `prkosEngine/tests/golden/` and compared on every
  run. A refactoring must leave them untouched. When a change of output is *intended*, run
  `cmake --build --preset release --target update-snapshots`, look at the diff, and commit the new
  goldens together with the code that caused them.
- **Terrain fixtures** (`engine.terrain.*`). The terrain generator must produce the same bytes on
  every platform. The tests compare its output, layer by layer, with fixtures in
  `prkosEngine/tests/fixtures/terrain`. See [terrain determinism](#terrain-determinism).
- **Repository rules** (`workspace.layers`, `workspace.links`). `tools/checkLayers.py` fails when an
  `#include` breaks the module layering; `tools/checkLinks.py` fails when a Markdown link points at
  a file that does not exist (the frozen `docs/history` and `assets/history` records are exempt).

The tests labelled `gui` need a display or a GPU. Those named `foundry.editor.*` open a hidden Foundry
window and drive a tool or a section of the inspector with synthetic mouse and keyboard events. Without
a display they report themselves as skipped; `ctest --preset release -LE gui` leaves them out entirely.

Pictures are not compared by any test. Check rendering by running the programs:

```sh
build/release/bin/foundry --open assets/levels/examples/set-in-rock.json --capture /tmp/foundry.png
build/release/bin/seed-and-sprocket --frames 300 --capture /tmp/game.png  # prints frame-time statistics
```

## Before you commit

1. `cmake --workflow --preset check` is green.
2. `cmake --build --preset release --target check-format` is green
   (`--target format` rewrites the files for you).
3. If you touched platform code, the build files or anything using the standard library in a new
   way: `cmake --preset windows && cmake --build --preset windows`.
4. If you touched memory management or threading: `cmake --preset asan && cmake --build --preset asan
   && ctest --preset asan`.
5. If the change affects frame time or generation time, measure it (see
   [PERFORMANCE.md](PERFORMANCE.md)) and put the numbers in the commit message.

Commit messages are written in English, in the imperative ("Add …", "Fix …"), and say *why* when the
diff does not.

## Versions

`--version` of every program prints the engine's version, the number of every component and the commit it
was built from. The numbers come from git on every build; commits need nothing for it. Only the first two
parts of the engine's version are set by hand, in [version.txt](../prkosEngine/version.txt). How they grow:
[buildInfo](../prkosEngine/buildInfo/README.md).

## Where things go

| You are adding | Put it in |
| --- | --- |
| something another game could use | a module of `prkosEngine/` |
| anything that *generates* content (shapes, terrain, textures) | `prkosEngine/procgen/` — never Foundry |
| how rooms are lit, or a new way to place lights | `assets/lighting/default.json`; [interiors](../prkosEngine/procgen/interiors/README.md) |
| an editing operation on a level (testable without a window) | `foundry/editing/` |
| an editor panel, tool or shortcut | `foundry/editor/`, `foundry/ui/`, `foundry/view/` |
| rules of *this* game (players, seeds, strikes, progression), testable without a window | `seedAndSprocket/play/` |
| how the game's characters and things are shown (skins, models) | `seedAndSprocket/stage/` |
| the game program itself (loop, camera, options) | `seedAndSprocket/game/` |
| a tuning panel, graph or view for characters | `puppetworks/` (logic in `workbench/`) |
| an Aether effect, or a panel of its workbench | `assets/effects/`; `michelsonMorley/` (logic in `studio/`) |
| a widget the tools need | `toolkit/` |
| a character's or an item's look | a skin folder under `assets/characters/` or `assets/items/` |
| an image, level, font, material, licence text | `assets/` |
| a script for developers | `tools/` |
| a test | next to the module: `prkosEngine/tests/`, `foundry/tests/`, `seedAndSprocket/tests/`, `puppetworks/tests/`, `michelsonMorley/tests/`, `nursery/tests/` |

### Adding an engine module

1. Create `prkosEngine/<name>/` with `include/prkos/<name>/` (public headers), `src/` (everything
   else) and a `CMakeLists.txt`:

   ```cmake
   # What the module is for, in one line.
   prkos_engine_module(<name> DEPENDS prkos::geometry PRIVATE_DEPENDS nlohmann_json::nlohmann_json)
   ```

   Add `DETERMINISTIC` when its results must be identical on every compiler and platform (all
   generators): the module is then compiled without floating-point contraction.
2. Add `add_subdirectory(<name>)` to `prkosEngine/CMakeLists.txt`, in layer order.
3. Add the module and the modules it may use to `ENGINE_MODULES` in `tools/checkLayers.py`.
4. Write a `README.md` in the module folder: what it is for, what it depends on, one usage example.

### Adding a test

Write `prkosEngine/tests/<area>/<name>Tests.cpp` with a plain `main` that returns non-zero on failure
and prints what it expected, then register it in the neighbouring `CMakeLists.txt` with `add_test`.
There is no test framework to learn: `testing/require.hpp` has a `require` that throws and one that
counts, for every test program, and `seedAndSprocket/tests/field.hpp` has the course and the session that
the tests of play begin with. Prefer checking *results* (a hash, a count, an invariant) over
checking calls.

### Starting a different game on Prkos Engine

The engine has no knowledge of Foundry or of Seed & Sprocket. A new game needs only:

```cmake
cmake_minimum_required(VERSION 3.25)
project(myGame LANGUAGES CXX)
add_subdirectory(path/to/prkosEngine prkosEngine)     # the engine builds stand-alone
add_executable(my-game main.cpp)
target_link_libraries(my-game PRIVATE prkos::engine)  # or single layers: prkos::level, prkos::render ...
prkos_compile_shaders(my_game_shaders "${CMAKE_BINARY_DIR}/bin/assets/shaders")
```

`seedAndSprocket/` is the worked example: about 600 lines that open a window, load a level, and run a
fixed-step loop.

## Terrain determinism

The rock terrain generator in `prkosEngine/procgen/terrain/` began as a port of a JavaScript
prototype (`terrainGen`, a separate repository). The prototype is no longer used: the terrain is
developed here, in C++, and must give the same bytes on every platform.

- `prkosEngine/procgen/terrain/DETERMINISM.md` has the rules that keep results bit-identical (number
  types, rounding, the order of random draws, the math library, sorting) and explains how to find
  the cause of a difference.
- The terrain fixtures pin what the generator produces today. When a change is meant to alter the
  terrain, run the tests to see that only the expected sections differ, then rewrite the fixtures
  and review the diff before committing it together with the change:

  ```sh
  cmake --build --preset release --target update-terrain-fixtures
  ```

  `core-reference.json` and `math-reference.json` are the exception: they define the arithmetic and
  are never rewritten.

Never edit the prototype repository from here; it has its own history and other work in progress.

## Working rules

These replace the phase reports of the earlier process (kept in [history/](history/) for reference).

- **Evidence lives in tests, not in prose.** A claim such as "output unchanged" is a golden
  snapshot; "works on Windows" is the cross-build. Do not write verification reports.
- **One page of status.** [STATUS.md](../STATUS.md) says what works, what is being worked on and
  what is known to be missing. Update it when that changes; keep it to one screen.
- **Small steps that stay green.** Every commit builds and passes the tests. Move code first, change
  behaviour second, in separate commits.
- **Delete, do not disable.** Code that is no longer used is removed; Git remembers it.
- **Measure before optimising, and after.** See [PERFORMANCE.md](PERFORMANCE.md).
- **Keep the three modules apart.** If Foundry or the game needs something reusable, it moves into
  the engine instead of being copied.
