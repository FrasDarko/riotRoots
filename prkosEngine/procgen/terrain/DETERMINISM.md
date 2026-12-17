# Terrain generator: how it stays deterministic

The generator must make the same decisions from the same curves, parameters and seed on every
machine, with every supported compiler and on any number of threads, so that a terrain authored in
Foundry is the terrain the game builds on Linux and on Windows. A last-bit difference in one double
is enough to tip a threshold somewhere later and change the rock. The rules below prevent that, and
the fixtures in `prkosEngine/tests/fixtures/terrain` prove it.

This file is for whoever changes the generator or its painter (`procgen/terrainPaint` follows the
same rules).

## 1. Where the code came from

The module began as a line-by-line port of the **terrainGen** JavaScript prototype (a separate
repository, commit `ee9e14c` of 2026-12-10). The C++ code is now the only implementation; the
prototype is no longer followed, run or compared with. Its traces are deliberate and stay:

- **"The reference"** in a comment means that prototype. Such comments say where a constant, a
  rule or a name came from; they are not a dependency.
- **Names** were kept so that the code reads like the design it came from: `L`, `NX`, `CAP_BAND`,
  the tables `layout::COVE`, `plates::BODY_PLATES` (`Rock.layout.COVE` ...). The clang-tidy naming
  check is off in this module and in `terrainPaint`; new code follows `docs/CODING-STANDARDS.md`,
  except where it extends a struct or table that uses the old names.
- **`jsm::` and `jsFormat.hpp`** reproduce JavaScript number semantics (rounding, 32-bit integer
  operations, the elementary functions of SpiderMonkey, `JSON.stringify` number formatting). The
  fixtures were first recorded with them, so they now *define* the arithmetic of every terrain.

| Prototype file | Here | Namespace |
|---|---|---|
| `core.js` | `core.hpp`, `src/core.cpp` | `prkos::terrain::core` |
| – (the JavaScript engine) | `jsMath.hpp`, `jsFormat.hpp`, `src/fdlibm.*`, `src/libmPow.*` | `prkos::terrain::jsm`, `prkos::terrain` |
| `layout.js` | `layout.hpp`, `src/layout*.cpp` | `prkos::terrain::layout` |
| `trace.js` | `trace.hpp`, `src/trace.cpp` | `prkos::terrain::trace` |
| `plates.js` | `plates.hpp`, `src/plates*.cpp` | `prkos::terrain::plates` |
| `ribs.js` | `ribs.hpp`, `src/ribs*.cpp` | `prkos::terrain::ribs` |
| `strata.js` | `strata.hpp`, `src/strata.cpp` | `prkos::terrain::strata` |
| `terrain.js`: the description, its JSON form, the collider | `description.hpp`, `src/description.cpp` | `prkos::terrain` |
| `terrain.js`: `build`, `walkLines` | `build.hpp`, `src/build.cpp` | `prkos::terrain` |
| `scene.js` | `scene.hpp`, `src/scene.cpp` | `prkos::terrain::scene` |
| `material.js`, `materialbake.js`, `render/gbuffer.js` | `procgen/terrainPaint` | `prkos::terrain::paint` |

Public headers are in `include/prkos/procgen/terrain/`. A header is public when another module or a
test needs it; helpers used by one source file stay in an unnamed namespace in that file.

## 2. Rules that keep the output identical

Do not reorder arithmetic that already exists unless the output is meant to change: a reordered sum
or a merged loop changes the last bit of a double. New code may be written freely, under these rules.

1. **Numbers are `double`.** Use `int` for indices and counts, but convert to `double` *before*
   dividing: `k / n` of two integers truncates.
2. **Stored widths are part of the result.** A `std::vector<float>` field rounds every value to
   float when it is stored, and an integer field holds only integers of its width. Changing the type
   of a field changes the output. When a float takes part in arithmetic, convert it to `double` first
   (`double(a[i]) - double(a[j])`, `double(a[i]) - 8`): C++ would otherwise compute in float
   precision, also for `float - int`.
3. **Rounding to an integer is `jsm::round`** (halves towards +∞), never `std::round`.
4. **32-bit integer operations** go through `jsm::toInt32`, `jsm::toUint32` and `jsm::imul`, which
   wrap instead of being undefined. Seeds are computed as `jsm::toUint32(seed * 2654435761.0) ^
   0x51a7eu` (the product is a double first). `core::ihash`, `core::perlin` and `core::Mulberry32`
   take `jsm::Int32` arguments, which wrap whatever they are given.
5. **Transcendental functions go through `jsm::`** (`sin`, `cos`, `tan`, `atan`, `atan2`, `exp`,
   `log2`, `pow`, `hypot`), never through `std::`: the C libraries differ in the last bit, `jsm`
   gives the same result everywhere. A square is `x * x`; any other power is `jsm::pow`.
   `std::sqrt`, `std::floor`, `std::ceil`, `std::abs`, `std::min`, `std::max` and `std::fmod` are
   exact on every platform and are used directly. (`jsm::pow` pins, in software, the `pow` of glibc
   on x86-64 that the math fixture was recorded with: `src/libmPow.cpp`.)
6. **Sorting is stable.** `std::stable_sort` with a strict comparator (`a.k < b.k`); `std::sort`
   orders equal elements differently in different standard libraries.
7. **Random streams are consumed in a fixed order.** A `core::Mulberry32` is passed by reference.
   Every draw moves every later draw of that stream, so a draw added or moved anywhere changes the
   rest of the terrain; a draw whose result is unused still counts. C++ leaves the order of
   arguments unspecified: in `f(rnd(), rnd())` draw into named locals first. **A new feature takes
   its own stream** (seeded from the parameters' seed and a constant of its own) instead of drawing
   from an existing one, so that the terrains without the feature stay exactly as they were.
8. **Iteration order is array order.** Never iterate an `std::unordered_map` or `std::unordered_set`
   into the result; use a vector, or an ordered container with a deterministic key.
9. **Option semantics are kept.** Several options keep the meaning they had in the prototype:
   `orElse(v, fallback)` takes the fallback also for 0 and NaN, `truthy(v)` is false for 0 and NaN
   (`src/plates.cpp`, `src/scene.cpp`, `src/ribsInternal.hpp`); an optional field is a
   `std::optional` or carries its default, as its comment says. Changing such a meaning changes the
   output for the inputs that use it.
10. **Output coordinates are rounded with `core::r2`** where they are rounded now; new output
    follows the same convention.
11. **No fused multiply-add.** The module and its tests are compiled with floating-point contraction
    off (`prkos_deterministic_math`). Do not add fast-math options or pragmas.
12. **No hidden inputs.** No clock, no global or static mutable state, no thread identity, no
    addresses in comparisons. Results do not depend on how many threads build at once.

Not part of the output, and free to change: timing, statistics counters, the order of work between
threads as long as each result is combined in a fixed order.

## 3. Writing style

- Comments explain *why* each constant and step exists; keep them when changing the code.
- Each public header starts with a `@file` / `@brief` block and a short `@code` usage example.
- Tables of constants are `inline constexpr` structs or `const` objects.
- The code is compiled with `-Wall -Wextra -Wpedantic -Wshadow` and warnings are errors.
- Follow `docs/CODING-STANDARDS.md` and `.clang-format` (4 spaces, 110 columns, camelCase), with the
  naming exception of section 1.

## 4. Tests and fixtures

`ctest -R engine.terrain` runs the programs of `prkosEngine/tests/terrain`. These compare with a fixture
in `prkosEngine/tests/fixtures/terrain` (the list is at the top of that folder's `CMakeLists.txt`); the
others check rules that hold for any terrain:

- `terrain_core_tests` and `terrain_math_tests` check the arithmetic itself: random numbers,
  hashes, noise, number formatting and every `jsm` function, bit for bit. Their fixtures were
  recorded once from SpiderMonkey 140 on x86-64 Linux and are **never re-recorded**: a failure there
  is a bug, usually a compiler option or a changed `jsm` function.
- One test per layer (`terrain_trace_tests`, `terrain_strata_tests`, `terrain_plates_tests`,
  `terrain_ribs_tests`) checks that layer alone, also for parameters the golden cases do not use.
- `terrain_golden_tests` runs the whole pipeline for eight cases and compares the FNV-1a hash of each
  section (`layout`, `terrain`, `collision`, `scene`); on a mismatch it reports the first differing
  value. The files also list how many parts of each kind were built, for the reader.
  `terrain_description_tests` reads the same files back: JSON round trip, collider, scene order.
- `terrain_pipeline_tests` does the same for 21 further inputs: preview builds, every build option,
  the other rib styles, the look without rib gaps, unusual parameters, a larger world and a world
  without curves. It also builds one terrain on four threads at once.
- `terrain_paint_tests` checks the material tables, the baked textures and 161 920 colours of the
  painter, and paints tiles for determinism and thread safety.

These fixtures pin what the generator produces today. **When a test fails and the change was not
meant to alter the terrain**, the change has a bug: find it (section 5). **When the change is meant
to alter the terrain:**

1. Run the tests first and read what differs: only the layers and sections the change should touch
   may differ. A feature behind a parameter whose default is "off" must leave every fixture as it
   is; that is the proof that the default really is off.
2. Rewrite the fixtures with what the code computes now:

   ```sh
   cmake --build --preset release --target update-terrain-fixtures
   ```

   Each program runs once with `--record` before its arguments (for one program:
   `build/release/bin/terrain_golden_tests --record prkosEngine/tests/fixtures/terrain/golden`). A
   recording of an unchanged generator rewrites every file byte for byte.
3. Review `git diff --stat prkosEngine/tests/fixtures/terrain`, look at the new terrain in Foundry,
   and commit the fixtures together with the change that caused them.

The fixtures hold with every supported compiler (checked with GCC on Linux and MSVC on Windows).
After a change to arithmetic, run the terrain tests with a second compiler when one is at hand.

## 5. Finding the cause of a difference

Find the first value that diverges, not the last. A difference upstream makes everything downstream
differ, so compare in pipeline order: layout → trace → plates / ribs / strata → description →
scene. The layer tests and the golden test already name the layer and the first differing value.

To go further, print the same intermediate value from the old and the new code and compare:

1. Check out the previous commit in a second worktree (`git worktree add ../terrain-before HEAD~1`)
   and build it.
2. In both, write the value with `JsonWriter` (`jsFormat.hpp`; it formats every double exactly)
   from a temporary line in a test or a throw-away program.
3. `diff` the two texts, then bisect inside the function that produced the first difference.
   Usual causes: a random draw added or moved, a float/double store, an integer division, `std::`
   math, `std::sort`, iteration of an unordered container, the order of evaluation of arguments, a
   new compiler option.

## 6. Options beyond the original design

Each defaults to the behaviour the fixtures were recorded with:

- `BuildOptions::projection`: the prototype's fixed `PROJECTION` made an option, so that a level can
  choose how steeply its world is seen; a level passes the rise of its `prkos::Perspective`. Every
  function that uses the projection takes it as a parameter (`py` of the plates, the sweep of the
  ribs).
