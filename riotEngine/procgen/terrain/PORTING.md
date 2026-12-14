# Terrain generator: how the port is kept faithful

This module is a C++ port of the pure layers of the **terrainGen** JavaScript prototype (a separate
repository; its `ARCHITECTURE.md` is the design document of the generator and its constants). The
JavaScript is the reference implementation. The port must make the same decisions from the same
seed, so that a terrain authored in Foundry is identical on every machine and in the game.

This file is for whoever ports another piece, or changes the generator later.

## 1. Map of the port

| Reference (`terrainGen/src`) | Here | Namespace |
|---|---|---|
| `core.js` (`Rock.core`) | `core.hpp`, `src/core.cpp` | `riot::terrain::core` |
| – (JavaScript itself) | `jsMath.hpp`, `jsFormat.hpp`, `src/fdlibm.*`, `src/libmPow.*` | `riot::terrain::jsm`, `riot::terrain` |
| `layout.js` (`Rock.layout`) | `layout.hpp`, `src/layout*.cpp` | `riot::terrain::layout` |
| `trace.js` (`Rock.trace`) | `trace.hpp`, `src/trace.cpp` | `riot::terrain::trace` |
| `plates.js` (`Rock.plates`) | `plates.hpp`, `src/plates*.cpp` | `riot::terrain::plates` |
| `ribs.js` (`Rock.ribs`) | `ribs.hpp`, `src/ribs*.cpp` | `riot::terrain::ribs` |
| `strata.js` (`Rock.strata`) | `strata.hpp`, `src/strata.cpp` | `riot::terrain::strata` |
| `terrain.js` (`Rock.terrain`): the description, its JSON form, the collider | `description.hpp`, `src/description.cpp` | `riot::terrain` |
| `terrain.js`: `build`, `walkLines` | `build.hpp`, `src/build.cpp` | `riot::terrain` |
| `scene.js` (`Rock.scene`) | `scene.hpp`, `src/scene.cpp` | `riot::terrain::scene` |

Not ported, on purpose: the legacy sections `layers` and `sprites` of the description (data for
the reference's old textured view; they consume no random numbers, so leaving them out changes
nothing else) and `toJSONC` (the commented export).

Public headers are in `include/riot/procgen/terrain/`. A header is public when another module or a
test needs it; helpers used by one source file stay in an unnamed namespace in that file.

The port follows reference commit `ee9e14c` (2026-12-10).

## 2. Rules that keep the output identical

**One C++ function per JavaScript function, same name, same order of statements.** Do not
"improve" an algorithm while porting it: a reordered sum or a merged loop changes the last bit of a
double, and a threshold somewhere later then decides differently. Restructure only where C++ forces
it, and keep the arithmetic expression by expression.

1. **Numbers are `double`.** Every JavaScript number is a double, including loop counters used in
   arithmetic. Use `int` for indices and counts, but convert to `double` *before* dividing:
   `k / n` in JavaScript is a real division.
2. **Typed arrays keep their width.** `Float32Array` → `std::vector<float>`, `Float64Array` and
   plain arrays → `std::vector<double>`, `Uint8Array` → `std::vector<std::uint8_t>`, `Int16Array` →
   `std::vector<std::int16_t>`, `Int32Array` → `std::vector<std::int32_t>`. A value is rounded to
   float exactly when it is *stored* in a `Float32Array`. When a float takes part in arithmetic,
   convert it to `double` first (`double(a[i]) - double(a[j])`, `double(a[i]) - 8`): C++ would
   otherwise compute in float precision, also for `float - int`.
3. **`Math.round` is `jsm::round`**, never `std::round` (halves go towards +∞).
4. **32-bit integer operations.** `x | 0` → `jsm::toInt32(x)`; `x >>> 0` → `jsm::toUint32(x)`;
   `Math.imul` → `jsm::imul`; `>>>` is a shift of a `std::uint32_t`; `>>` of an `std::int32_t`.
   `a >> 1` on a non-negative index is plain integer halving. Seeds such as
   `((seed * 2654435761) ^ 0x51a7e) >>> 0` are computed as `jsm::toUint32(seed * 2654435761.0) ^
   0x51a7eu` (the product is a double in the reference; `^` then wraps it).
   `core::ihash`, `core::perlin` and `core::Mulberry32` take `jsm::Int32` arguments, which apply
   `| 0` to whatever they are given.
5. **Transcendental functions go through `jsm::`** (`sin`, `cos`, `tan`, `atan`, `atan2`, `exp`,
   `log2`, `pow`, `hypot`), never through `std::`. `jsm` reproduces the reference engine's results
   bit for bit on every platform. `x ** 2` is `x * x`; any other `**` or `Math.pow` is `jsm::pow`.
   `Math.sqrt`, `Math.floor`, `Math.ceil`, `Math.abs`, `Math.min`, `Math.max` are exact everywhere:
   use `std::sqrt`, `std::floor`, `std::ceil`, `std::abs`, `std::min`, `std::max`.
   A caveat about `Math.pow`: the reference engine multiplies for the exponents 0 to 4, takes a
   square root for ±0.5, raises integers exactly, and hands everything else to the *C library* of
   the machine it runs on. The reference is therefore not portable in its last bit there. `jsm::pow`
   pins the behaviour of the machine the fixtures were recorded on (x86-64 Linux, glibc with fused
   multiply-add) in software (`src/libmPow.cpp`), so the port gives that same result everywhere.
   Record `math-reference.json` on such a machine only.
6. **Sorting is stable.** `Array.prototype.sort` → `std::stable_sort`, with the comparator
   `(a, b) => a.k - b.k` becoming `a.k < b.k`.
7. **Random streams are consumed in the same order.** A `core::Mulberry32` is passed by reference
   wherever the reference passes the `rnd` function. Every call to `rnd()` in the reference must
   happen here, at the same point, even when its result is unused. Watch C++ evaluation order:
   in `f(rnd(), rnd())` the order is unspecified. Draw into named locals first.
8. **Iteration order is array order.** The `Map`s and `Set`s of the reference are caches or
   membership tests; when one is iterated, preserve insertion order (use a vector, not
   `std::unordered_map`).
9. **JavaScript truthiness and defaults.** `a || b` yields `b` also when `a` is `0`, `NaN` or `""`;
   `a ?? b` only when `a` is null/undefined. `Math.hypot(dx, dy) || 1e-9` therefore means "replace
   zero". An optional field (`e.through`, `opts.walk`) becomes `std::optional` or a field with the
   reference's default, whichever the code reads more naturally with; say which in a comment.
10. **Output coordinates are rounded with `core::r2`** exactly where the reference rounds them.
11. The module is compiled with floating-point contraction off (no fused multiply-add). Do not
    add compiler-specific fast-math options or pragmas.

Things that do **not** need to be preserved: timing statistics (`performance.now`), and the
`Rock.modules` registry used by the demo's Web Workers.

## 3. Writing style

- The reference is well commented; carry the comments over, adapted to the C++ names. They are the
  documentation of *why* each constant and step exists.
- Each public header starts with a `@file` / `@brief` block and a short `@code` usage example.
- JavaScript objects become structs with the same field names. Tables of constants
  (`Rock.layout.COVE`, ...) become `inline constexpr` structs or `const` objects of the same name.
- The code is compiled with `-Wall -Wextra -Wpedantic -Wshadow` and warnings are errors. The
  reference shadows names freely; rename the inner variable.
- Follow `docs/CODING-STANDARDS.md` and `.clang-format` (4 spaces, 110 columns, camelCase).

## 4. Checking a port against the reference

The reference runs locally under `gjs` (SpiderMonkey). No browser is needed for the pure layers.

```sh
# Run any snippet with the reference modules loaded (global `Rock`):
echo 'print(JSON.stringify(Rock.layout.DEFAULTS))' > /tmp/snippet.js
tools/terrain-reference/jsrun.sh /tmp/snippet.js

# Reproduce the golden hashes of the reference:
tools/terrain-reference/jsrun.sh tools/terrain-reference/golden.js
```

`TERRAINGEN` selects the checkout of the reference (default `/projects/terrainGen`). Treat that
checkout as read-only.

Three levels of tests live in `riotEngine/tests/terrain`:

- `terrain_core_tests` and `terrain_math_tests` compare layer 0 and the math functions with
  recorded values, bit for bit.
- One test per layer (`terrain_trace_tests`, `terrain_strata_tests`, `terrain_plates_tests`,
  `terrain_ribs_tests`, `terrain_description_tests`) compares that layer alone with fingerprints
  recorded by the matching `tools/terrain-reference/*Reference.js`, also for parameters the golden
  cases do not use.
- `terrain_golden_tests` runs the whole pipeline for the seven golden cases and compares the FNV-1a
  hash of each section (`layout`, `terrain`, `collision`, `scene`) with the reference. A matching
  hash means the port is exact for that case. On a mismatch it reports the first differing value.
  (The golden `terrain` hash covers the legacy sections too, so that section is compared as text
  with the golden description read and written back.)
- `terrain_pipeline_tests` does the same for 21 further inputs recorded by
  `tools/terrain-reference/pipelineReference.js`: preview builds, every build option, the other
  rib styles, the older look without rib gaps, unusual parameters, a larger world and a world
  without curves. It also builds one terrain on four threads at once.

**When a hash differs**, find the first value that diverges, not the last. Print the same
intermediate from both sides and compare:

1. In a snippet, call the reference function and `print(JSON.stringify(value))`.
2. In C++, write the same value with `JsonWriter` (it formats numbers exactly as `JSON.stringify`)
   from a small throw-away program or a temporary line in the test.
3. `diff` the two texts. Then bisect inside the function that produced the first difference:
   usually a missed `rnd()` call, a float/double store, an integer division, or `std::` math.

Compare layer by layer in pipeline order (layout → trace → plates / ribs / strata → description →
scene); a difference upstream makes everything downstream differ.

## 5. When the reference changes

1. Pull the reference and read its diff of `src/`.
2. Apply the same change to the matching C++ function.
3. Copy `tests/golden/*.json` to `riotEngine/tests/fixtures/terrain/golden/`, regenerate the
   fixture of every layer whose file changed (`tools/terrain-reference/<layer>Reference.js`, the
   command is in the first lines of each script) and `pipeline-reference.json`, and run the
   terrain tests.
4. Update the commit named in section 1.

## 6. Where the port goes beyond the reference

Options only, each defaulting to what the reference does, so that the reference tests see no
difference:

- `BuildOptions::projection` is the reference's `PROJECTION` constant made an option. Every
  function that takes the projection already takes it as a parameter in the reference too
  (`py` of the plates, the sweep of the ribs); a level passes the rise of its `riot::Perspective`.
