# Coding standards

These rules apply to all first-party code in `prkosEngine/`, `foundry/` and `seedAndSprocket/`, tests
included. The aim is code that a person who has never seen the project can read, change and trust.
Most of the mechanical rules are enforced by tools, so that reviews can be about design.

Everything in the repository — identifiers, comments, documents, commit messages, text shown in the
programs — is written in English.

## 1. Structure

**One responsibility per unit, and a home that says what it is.** A header's folder tells the
reader its layer (see [ARCHITECTURE.md](ARCHITECTURE.md)). If you cannot decide where a new file
belongs, the design is not finished yet.

**Depend downwards only.** A module includes only the modules it lists in its `CMakeLists.txt`.
`tools/checkLayers.py` is the written form of the rules and runs with the tests.

**Keep generation pure.** Everything that produces level content is a function of its inputs and a
seed: no clock, no global state, no SDL, no user interface. The same input gives the same bytes on
Linux and Windows, in debug and release. That is what makes golden tests, caching and background
generation possible.

**Separate what is authored from what is derived.** A level file holds what the designer drew and
chose. Meshes, collision, textures and layouts are derived from it and can be thrown away and
recomputed at any time. Never save derived data into the authored document.

**Prefer plain data and free functions; use a class when there is an invariant to protect.**

```cpp
// Stateless mathematics: a free function.
double ringArea(const Ring& ring);

// A resource with a lifetime, or data with an invariant: a class whose constructor establishes it.
class Collider {
public:
    explicit Collider(const Description& terrain, double cell = 16);
    bool solid(double x, double y) const;      // safe from several threads: nothing is mutated
private:
    ...
};
```

**Own by value.** Members and return values are values or `std::vector`s; exclusive dynamic
ownership is `std::unique_ptr`; `std::shared_ptr` only when there really are several owners.
Borrowed views (`std::span`, `std::string_view`, references kept in a member) get a comment that
says how long the borrowed thing must live.

**No speculative generality.** Add an interface, a template parameter or a configuration option
when a second real use exists, not before.

## 2. Names

| Thing | Style | Example |
| --- | --- | --- |
| types, enums, enumerators, concepts, aliases | `UpperCamelCase` | `LevelDocument`, `PlateKind::Cap` |
| functions, variables, parameters, members, constants | `lowerCamelCase` | `ringArea`, `unitsPerMetre` |
| namespaces | lowercase or `lowerCamelCase` | `prkos::terrain::layout` |
| files and folders | `lowerCamelCase` | `levelDocument.hpp`, `procgen/terrainPaint/` |
| CMake targets | `prkos_<module>`, alias `prkos::<module>` | `prkos::render` |
| tests | `<product>.<module>.<what>` | `engine.terrain.golden` |

Names say what a thing *is*, with its unit when it has one: `widthMetres`, `rotationRad`,
`elapsedSeconds`, `WorldPoint`, `PixelPoint`. Short mathematical names (`x`, `y`, `t`, `n`) are fine
inside a formula that makes their meaning obvious.

One deliberate exception: `prkosEngine/procgen/terrain` and `terrainPaint` keep the identifiers of
the JavaScript prototype they were ported from (`L`, `NX`, `CAP_BAND`, …). New code there follows
this document except where it extends a struct or table that uses those names; see that module's
`DETERMINISM.md`, section 1.

A second one: the tuning tables of `prkosEngine/motion/biped` (`tuning.hpp`) keep the nesting and the
key names of the tables of the JavaScript prototype they were ported from (`GAIT.batLow.regrip` is
`tuning.gait.batLow.regrip`), so that a number can be traced to its source. Only names that collide
with macros of `windows.h` (`near`, `far`) differ.

## 3. Layout

Formatting is not a matter of taste here: `.clang-format` decides.

```sh
cmake --build --preset release --target format         # rewrite
cmake --build --preset release --target check-format   # verify
```

Four spaces, 110 columns, braces around every controlled statement, one statement per line, a blank
line between the logical stages of a function. Include order: the file's own header, other project
headers, third-party headers, standard headers.

## 4. Comments

Comments are part of the deliverable. Code without them is not finished; comments that no longer
match the code are a defect.

**Every public header starts with what the module is for and an example of using it.**

```cpp
/// @file
/// @brief Point queries against the collision of a terrain.
/// @details Units are world units, x to the right, y downwards. ...
///
/// @code
///   Collider collider(terrain);            // build once
///   if (collider.solid(x, y)) { ... }      // query as often as needed, from any thread
/// @endcode
```

**Every public type, function and non-obvious field has a Doxygen comment** (`@brief`, `@param`,
`@return`, `@pre`, `@note`, `@warning` as needed) that answers what a caller cannot see from the
signature: units and coordinate frame, valid ranges, who owns what, what happens on failure, whether
it may be called from several threads, how expensive it is.

**Inside functions, comment the *why*.** Name each stage of a long algorithm, explain a tolerance or
a magic number where it is used, and say what was tried and rejected when the obvious approach is
wrong. Do not narrate what the next line plainly does.

```cpp
// Corners are nudged off the lattice so that none ever sits exactly on a vertex of a ring:
// a scanline through a vertex would count its two edges as two crossings or as none.
const double nudge = 0.0137;
```

**Every module folder has a `README.md`**: purpose, dependencies, the main headers, one example.

## 5. Errors

- Broken *input* (a missing file, malformed JSON, an impossible parameter) throws
  `std::runtime_error` with a message that names the file and the field. Programs catch it at the
  top, print it and exit with a non-zero code.
- Broken *assumptions inside the code* are `assert`s.
- Generators never fail on valid input; they return an empty or degenerate result instead and say
  so in their contract.
- Destructors and frame-loop code do not throw.

## 6. Performance

The game must run well on weak hardware, so cost is a design input, not a later repair.

- Know how often code runs: **per frame**, **per edit**, **per level load**, **once at build time**.
  Work belongs in the rarest category that can hold it. Anything expensive is computed once, cached,
  and invalidated by a stated cause.
- In per-frame code: no heap allocation, no file access, no locks that a worker can hold for long,
  no work for things that are off-screen.
- Store bulk data contiguously (`std::vector` of plain structs) and process it in batches.
- Long jobs (generation, texture baking) run on worker threads with immutable inputs and publish
  their result in one step; the frame loop only polls.
- Every cache documents what it holds, what invalidates it and how much memory it may take.
- Changes to hot paths come with numbers: median, p95 and maximum frame or edit time, on a named
  machine. [PERFORMANCE.md](PERFORMANCE.md) says how to measure.

## 7. Portability

- Standard C++20 only; no compiler extensions (`CMAKE_CXX_EXTENSIONS` is off).
- Fixed-width integers (`std::int32_t`, …) wherever size matters; never assume `long` is 64 bits.
- Paths are `std::filesystem::path`, built with `/`, never by string concatenation.
- SDL is the only door to the operating system, and only `platform` and `render` include it.
- Results that must be identical across platforms come from modules marked `DETERMINISTIC` and
  avoid the C library's transcendental functions (the terrain module carries its own).
- The Windows build is cross-compiled with `cmake --preset windows`; keep it green.

## 8. Tests

A change in behaviour comes with a test that fails without it. Generators are guarded by golden
snapshots and reference hashes, editing operations by head-less tests of `foundry/editing`. See
[DEVELOPMENT.md](DEVELOPMENT.md#tests).
