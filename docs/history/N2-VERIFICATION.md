# N2 verification · Native organic structural geometry

## What runs

Foundry generates its silhouettes from metric input with the shared C++20 implementation. Nine selectable examples and three seeds exercise the same generator. The original N1 profile and registered sprite remain available with `foundry --metric`. The game executable continues to link the shared library and print its version.

| Stage | Implementation and comparison |
|---|---|
| Sections | `sections.cpp` builds deck beams, shafts, expanded feet, shoulders, paired arch legs, openings and distance-registered guides. Four isolated calls exercise a beam, column, arch leg and branch. Every returned coordinate, aperture, guide position, guide length, role and ID matched the locked JS comparator. |
| Planning | `planner.cpp` validates authored input, chooses bearing chains using local seeds, retries blocked proposals, commits joints and edges, protects joints against apertures and validates complete anchoring. All 27 pre-union results matched, including candidate outcomes, part order, support identities and rejected drafts. |
| Union | `contours.cpp` scans individual castings including their own apertures, combines signed distances on sparse 32 × 32 tiles, resolves saddles and traverses closed rings. The grid is 0.065 m, the signed band 0.18 m and the blend width 0.17 m. Only distance buffers and tile writes round to Float32. Sample and traversal order remain significant. |
| Application boundary | `organic.hpp` exposes owned input and results without SDL or Node. The lab uses the N1 camera. A case or seed change regenerates the cached world. Navigation, resizing and overlay controls only redraw it. Test-only adapters accept a narrow 4.2 envelope and emit the reference field order. |

## Protected fingerprints

The oracle reads committed Git objects at `11a1acfaef16ef4816ae8a87f8e79a50e2df77b1`. Its full organic implementation and examples match approved revision `268ddf37b1e5434293a05714e81d83c000f2a3e1`. For every case, the harness compares the complete object, including ordered rings, then hashes the canonical JSON using SHA-256. Numeric canonicalization is the original JavaScript `Number(v.toFixed(8))`. The table gives the first 12 hex digits of each matching full digest. The [immutable manifest](../../../Kovnica/provjere/odobrena-organika.json) contains all 64 digits.

| Case | Seed 7 | Seed 37 | Seed 144 |
|---|---|---|---|
| A | `337a5443238d` | `31991a91b230` | `ad676a90b371` |
| B | `cc2933da272a` | `22c64961a104` | `a3b1a475d47d` |
| C | `a5995cdc28c3` | `8830b529d396` | `32bd66353997` |
| D | `c3bf975a9071` | `997814ee614d` | `55b10dfb3909` |
| E | `7e0024c4ad8e` | `f62c17eaa371` | `eae2dd406869` |
| F | `1caa3adb39b8` | `fb700db405c9` | `b2ab1ad51e24` |
| G | `19cc095f6462` | `a14033a23232` | `168a55ff8cbd` |
| H | `3e01351d5d23` | `8103b8713993` | `09c757392da3` |
| I | `51f65aa3e0d3` | `1b2d69bcaf0b` | `9b57dde292bc` |

These results establish exact canonical fingerprints on the tested Linux toolchain. Transcendental operations can differ below canonical precision across math libraries. The comparator reports the case, seed, containing IDs where available, field path and both values on a discrepancy.

## Invariants and special cases

The extended development harness ran the original regression assertions on native results. The historical suite counted 91 scaled, seeded and asymmetric configurations. Its additional requests exercised direct columns, multi-floor stability, competing anchors, protected corridors, rejected decks and a second structure 87 km away. Its 127 native calls include repetitions, input reversals and the intentionally invalid version. Valid results were also compared field by field to the full reference. The suite checked continuity, intersections, holes, material at graph joints, rooted outer islands, reservation clearance, strictly local variation in the exercised cases, metadata and unmodified gameplay coordinates.

Native-only CTest independently corrupted a graph edge, rejected a self-loop with coincident endpoints, removed roots and displaced a joint by 0.25 m. Adding a second assembly 87 km away preserved every original ring with exact point equality and vertex order. It also exercised a valid direct bearing, rejected support, unsupported draft, invalid tread and two castings meeting on a grid line. The joined result had one ring and contained the sample at the shared seam. Existing N1 seed, point spacing, metric, transform and camera tests ran in both build types.

## Visual evidence

The comparison uses identical per-case bounds and scale for all three columns. It samples the center of each pixel and pairs all ring crossings, preserving holes. The third column overlays registered material in gray and highlights differing pixels in red. At seed 37, **all nine cases had zero differing silhouette pixels** at their recorded scales. H has two authored drafts and zero material. Its red annotations show the authored surfaces. The SHA checks above compare full-resolution coordinates independently of this display sampling.

![C++ and JS silhouettes with a metric scale bar and registered difference overlay](../../assets/history/images/n2-parity.png)

| Native capture | Conditions |
|---|---|
| [Open factory, C/37](../../assets/history/images/n2-foundry.png) | Foundry captured its own 960 × 600 drawable on X11, SDL GPU Vulkan, Intel HD Graphics 5500 and Mesa 23.2.1. All five decks were built. |
| [Reserved shaft, G/144](../../assets/history/images/n2-inspection.png) | Live X11 window. Selected case 7, advanced the seed, toggled graph by keyboard and part outlines by mouse, panned and refitted. The shaft is outlined in violet. Authored mounts include the unused mount inside it. |
| [Unsupported decks, H/37](../../assets/history/images/n2-drafts.png) | Native SDL software capture with dummy video. Rejection text comes from the planner for each authored surface. |

## Generation timings

Intel Core i5-5200U (2.20 GHz nominal, four logical CPUs), Linux x86-64, GCC 11.4, CMake/Ninja Release (`-O3 -DNDEBUG -ffp-contract=off` for the core). Each case used seed 37, three warmups and 31 measured generations in one process. The table uses the 16th, 30th and 31st sorted samples. Each stage has its own distribution. Planning includes validation, clearance tests and bookkeeping, less section-construction and graph instrumentation. Section time includes speculative castings discarded by the planner. Graph time includes publication, column connections and rooting checks. Union includes rasterization and stitching. Total excludes process startup, JSON transport, drawing and destruction after the return. JS totals use the same inputs and warmup/sample counts in the locked Node 24 VM harness. Timing is host- and harness-specific.

| Case / stage | Median (ms) | p95 (ms) | Maximum (ms) |
|---|---:|---:|---:|
| A / planning | 0.009 | 0.018 | 0.025 |
| A / sections | 0.150 | 0.194 | 0.199 |
| A / graph | 0.028 | 0.041 | 0.055 |
| A / union | 2.614 | 2.772 | 2.871 |
| A / total | 2.812 | 2.999 | 3.055 |
| A / JS total | 134.868 | 203.029 | 238.567 |
| D / planning | 0.181 | 0.235 | 0.285 |
| D / sections | 0.542 | 0.632 | 0.780 |
| D / graph | 0.272 | 0.328 | 0.356 |
| D / union | 14.141 | 14.987 | 15.991 |
| D / total | 15.186 | 16.058 | 16.970 |
| D / JS total | 663.938 | 709.682 | 722.172 |

## Reproduce on Linux

Configure each Linux preset with `-DRIOT_REFERENCE_NODE=/absolute/path/to/node` to enable the live oracle and leave the locked sibling checkout accessible. On this host Electron in Node mode supplied Node 24.22.1. Native applications and pure C++ tests do not load Node. Use a headless shell for all generator tests.

```sh
cmake --preset linux -DRIOT_REFERENCE_NODE=/absolute/path/to/node
cmake --build --preset linux
ctest --preset linux
cmake --build --preset linux --target check-format check-style
cmake --preset linux-release -DRIOT_REFERENCE_NODE=/absolute/path/to/node
cmake --build --preset linux-release
ctest --preset linux-release
node tools/organic-parity.mjs build/linux-release/organic_probe bench
node tools/organic-parity.mjs build/linux-release/organic_probe visual build/organic-comparison.json
python3 tools/compareSilhouettes.py build/organic-comparison.json build/organic-comparison.png
```

Use a separate Debug build directory with `-fsanitize=address,undefined -fno-omit-frame-pointer` for instrumentation. Linux Debug and Release each run nine CTest entries with the oracle enabled. The [retrospective report](CODE-QUALITY-REVIEW.md) records the final compiler, formatting, analyzer and sanitizer results.

## Decisions, limits and next phase

The production API takes typed input. The narrow comparison protocol and UTF-16 serializer live in tests. The membership of a structural casting never adds gameplay collision. Unsupported paths return decisions alongside their original profile. The lab uses a simple even-odd fill to expose the actual rings. It provides no material rendering, document editing or game simulation. On the measured cases the contour pass dominates native generation time. Camera-only changes reuse generated contours but do project and rasterize them each frame.

Windows x64 needs an explicitly authorized build and execution on that toolchain, including all 27 hashes, native invariants, DPI and backend verification. The next recommended phase is a small versioned document adapter with save/reopen and one local-edit scenario. Verify stable IDs, explicit handling of unknown versions, reservation ownership and an unchanged distant structure. N3 implementation remains pending. [Migration roadmap](MIGRATION.md) · [Windows checklist](WINDOWS-VERIFICATION.md)
