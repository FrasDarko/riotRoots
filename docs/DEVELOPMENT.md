# Development workflow

How to build, run, test and change this workspace. For what the code is, read
[ARCHITECTURE.md](ARCHITECTURE.md); for how it should look, [CODING-STANDARDS.md](CODING-STANDARDS.md).

## The short version

```sh
cmake --workflow --preset check      # configure + build + run every test (optimised build)
build/release/bin/foundry            # the level editor
build/release/bin/riot-roots         # the game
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
| `gjs` | re-running the terrain reference | optional, only for [terrain reference work](#terrain-reference) |

Dear ImGui (used by Foundry only) is downloaded on first configure and verified by hash. To build
offline, unpack v1.91.9b into `.local/imgui-1.91.9b` or pass `-DRIOT_IMGUI_DIR=<path>`.

Nothing is installed system-wide by the build, and no third-party source or binary is committed.

## Presets

Every preset builds into `build/<preset>/`, puts executables into `build/<preset>/bin/` and stages the
media they need into `build/<preset>/bin/assets/`.

| Preset | Use it for | Build type |
| --- | --- | --- |
| `release` | everyday work and measurements | `RelWithDebInfo` |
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
| `RIOT_BUILD_FOUNDRY` | ON | build the editor |
| `RIOT_BUILD_GAME` | ON | build the game |
| `RIOT_BUILD_PROBES` | ON | build interactive GPU measurement tools |
| `RIOT_WARNINGS_AS_ERRORS` | OFF (ON in presets) | fail on any first-party warning |
| `RIOT_ENABLE_LTO` | OFF (ON in `shipping`) | link-time optimisation |

## Tests

```sh
ctest --preset release                       # everything
ctest --preset release -R engine.terrain     # one area (regular expression on the test name)
ctest --preset release -R engine.snapshot --output-on-failure
```

Test names say which module they guard: `engine.<module>.<what>`, `foundry.<what>`,
`riot-roots.<what>` and `workspace.<what>` for rules about the repository itself.

Three kinds of test carry most of the weight:

- **Golden snapshots** (`engine.snapshot`). The procedural generators are deterministic, so their
  complete output for a set of levels is stored in `riotEngine/tests/golden/` and compared on every
  run. A refactoring must leave them untouched. When a change of output is *intended*, run
  `cmake --build --preset release --target update-snapshots`, look at the diff, and commit the new
  goldens together with the code that caused them.
- **Reference identity** (`engine.terrain.*`). The terrain generator is a port of a JavaScript
  prototype and must produce the same bytes. The tests compare hashes of its output with hashes
  recorded from the reference. See [terrain reference](#terrain-reference).
- **Repository rules** (`workspace.layers`, `workspace.links`). `tools/checkLayers.py` fails when an
  `#include` breaks the module layering; `tools/checkLinks.py` fails when a Markdown link points at
  a file that does not exist (the frozen `docs/history` and `assets/history` records are exempt).

One test needs a display: `foundry.editor.terrain-tool` (label `gui`) opens a hidden Foundry window
and drives the Terrain tool and the camera with synthetic mouse and keyboard events. Without a
display it reports itself as skipped; `ctest --preset release -LE gui` leaves it out entirely.

Pictures are not compared by any test. Check rendering by running the programs:

```sh
build/release/bin/foundry --open assets/levels/examples/works.json --capture /tmp/foundry.png
build/release/bin/riot-roots --frames 300 --capture /tmp/game.png     # prints frame-time statistics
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

## Where things go

| You are adding | Put it in |
| --- | --- |
| something another game could use | a module of `riotEngine/` |
| anything that *generates* content (shapes, terrain, textures) | `riotEngine/procgen/` — never Foundry |
| an editing operation on a level (testable without a window) | `foundry/editing/` |
| an editor panel, tool or shortcut | `foundry/editor/`, `foundry/ui/`, `foundry/view/` |
| rules of *this* game (player, enemies, progression) | `riotRoots/game/` |
| an image, level, font, material, licence text | `assets/` |
| a script for developers | `tools/` |
| a test | next to the module: `riotEngine/tests/`, `foundry/tests/` |

### Adding an engine module

1. Create `riotEngine/<name>/` with `include/riot/<name>/` (public headers), `src/` (everything
   else) and a `CMakeLists.txt`:

   ```cmake
   # What the module is for, in one line.
   riot_engine_module(<name> DEPENDS riot::geometry PRIVATE_DEPENDS nlohmann_json::nlohmann_json)
   ```

   Add `DETERMINISTIC` when its results must be identical on every compiler and platform (all
   generators): the module is then compiled without floating-point contraction.
2. Add `add_subdirectory(<name>)` to `riotEngine/CMakeLists.txt`, in layer order.
3. Add the module and the modules it may use to `ENGINE_MODULES` in `tools/checkLayers.py`.
4. Write a `README.md` in the module folder: what it is for, what it depends on, one usage example.

### Adding a test

Write `riotEngine/tests/<area>/<name>Tests.cpp` with a plain `main` that returns non-zero on failure
and prints what it expected, then register it in the neighbouring `CMakeLists.txt` with `add_test`.
There is no test framework to learn. Prefer checking *results* (a hash, a count, an invariant) over
checking calls.

### Starting a different game on Riot Engine

The engine has no knowledge of Foundry or of Riot Roots. A new game needs only:

```cmake
cmake_minimum_required(VERSION 3.25)
project(myGame LANGUAGES CXX)
add_subdirectory(path/to/riotEngine riotEngine)     # the engine builds stand-alone
add_executable(my-game main.cpp)
target_link_libraries(my-game PRIVATE riot::engine)  # or single layers: riot::level, riot::render ...
riot_compile_shaders(my_game_shaders "${CMAKE_BINARY_DIR}/bin/assets/shaders")
```

`riotRoots/` is the worked example: about 600 lines that open a window, load a level, and run a
fixed-step loop.

## Terrain reference

The rock terrain generator in `riotEngine/procgen/terrain/` is a line-by-line port of the JavaScript
prototype kept in a separate repository (`terrainGen`). The prototype stays the place where the look
of the terrain is developed; this workspace follows it.

- `riotEngine/procgen/terrain/PORTING.md` lists which JavaScript file became which C++ file and the
  rules that keep results bit-identical (number formatting, rounding, the order of random draws, the
  math library).
- `tools/terrain-reference/jsrun.sh` runs the prototype head-less under `gjs`, so that intermediate
  values can be compared when a hash differs:

  ```sh
  TERRAINGEN=/path/to/terrainGen tools/terrain-reference/jsrun.sh tools/terrain-reference/golden.js
  ```

- To follow a new version of the prototype: update the checkout, re-run `golden.js`, copy its
  `tests/golden/*.json` into `riotEngine/tests/fixtures/terrain/golden/`, port the diff of each
  changed file, and make `ctest -R engine.terrain` green again.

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
