# Retrospective code-quality review

## Scope and inventory

Reviewed the entire Native first-party C++ tree through N2, including the original entry points, shared N1 modules, application resource management, native lab, generator, test executable code and test adapter. The following inventory covers all **27** header and implementation files in the final tree.

| Responsibility | Reviewed files | Result |
|---|---|---|
| Application lifecycle and identity | `apps/foundry.cpp`, `apps/riotRoots.cpp`, `include/riot/buildInfo.hpp`, `src/buildInfo.cpp` | Kept video lifetime scoped outside window/resources. Reviewed event flow, drawable sizing, focus and capture paths. Documented console side effects and error result. |
| World metrics and local seeds | `include/riot/worldScale.hpp`, `src/worldScale.cpp`, `include/riot/localSeed.hpp`, `src/localSeed.cpp` | Documented meter axes, clockwise radians, collinearity tolerance, optional heights, UTF-16 encoding and safe integers. Socket identity now calls the same composite-ID operation as the planner. |
| Camera | `include/riot/camera.hpp`, `src/camera.cpp` | Documented logical-to-physical units, viewport preconditions, zoom bounds and the compensating translation that keeps the cursor anchored. |
| SDL resources and metric fixture | `apps/foundry/graphics.hpp`, `graphics.cpp`, `scene.hpp`, `scene.cpp` | Graphics exclusively owns the SDL handles. Clients borrow the draw target. Shader binding, drawing the registered plate and restoring state belong to the resource owner. The window, device and shader lifetime order is documented. |
| Laboratory | `apps/foundry/lab.hpp`, `lab.cpp`, `labCases.cpp` | Encapsulated request, derived world and independent overlays. Checked selection, cache invalidation, input ownership, projection, even-odd fill and English help against actual controls. The cases contain only authored inputs. |
| Organic contracts and sections | `include/riot/organic.hpp`, `src/organic/sections.hpp`, `sections.cpp` | Documented geometry and graph semantics, units, ownership, rejection states and determinism. Added local explanations for shaft flare, aperture clearance, variable web profiles and positive-area joins. |
| Planner and union | `src/organic/planner.hpp`, `planner.cpp`, `contours.cpp` | One request-scoped planner owns proposals, station reuse and graph publication. Factored out the arm reach/crown decision. Sparse field owns tile indices and insertion order. Documented the tie-break evaluation order, retry policy, graph endpoint tolerance, Float32 writes, saddle pairing and edge-identity traversal. |
| Regression executables | `tests/metricTests.cpp`, `organicTests.cpp`, `organicProbe.cpp`, `organicIo.hpp` | Documented the stream/encoding contract, limited fixture-compatible aliases to tests, preserved existing seed and camera vectors. Independently tested a geometrically valid self-loop and checked that adding a remote assembly leaves the original contour coordinates and vertex order intact. |

## Conventions applied

Renamed first-party functions, methods, fields, parameters and constants to descriptive lowerCamelCase. The old source stems `build_info`, `local_seed`, `world_scale`, `riot_roots`, `metric_tests`, `organic_io` and `organic_probe` now use lowerCamelCase. Updated actual includes, CMake sources and document links. Types use UpperCamelCase. Small coordinate, edge and interpolation indices retain conventional mathematical names where their role is clear.

Reviewed and formatted every C++ header and source under the four first-party source directories. clang-format, EditorConfig and VS Code settings agree on four spaces and the 110-column target. clang-tidy checks naming and braces with violations promoted to errors. The SDK bootstrap pins the analyzer and its resource headers to Ubuntu's LLVM 13.0.1 package version. They are development tools under Apache-2.0 with LLVM exceptions. No additional library is linked into the applications.

Each header documents its responsibility. The public entry points describe ownership, assumptions, physical units, side effects and numerical or concurrency constraints where applicable. Implementation comments are located beside the algorithmic decisions. Value records remain simple for transport and computation. Independent geometric operations and deterministic hashes remain free functions. Stateful resources and coordinated generation have narrow ownership boundaries.

## Compatibility exceptions and preservation

- The immutable N1 generated fixture contains C++ expressions with eleven historical snake_case names. Eleven test-only aliases adapt them to current APIs. Each individual exception is annotated for clang-tidy. The fixture and its generator retain the exact N1 Git contents.
- SDL field and function names, standard-library identifiers, CMake target/preset names, command-line flags and established serialized tags keep their contractual spelling. Historic names in the example inputs and reference filenames remain exact Unicode data because seeds and graph identities depend on them. English labels are used in the UI.
- The tests compare the ordered 4.2 schema and all 27 original fingerprints without changing the manifest or increasing a tolerance. No geometric simplification was made for style. The N1 foot-plate asset, registration and source shader are unchanged. No production code was removed as dead without evidence. The socket-ID path was consolidated, and the renderer no longer exposes ownership of its internal handles.
- No first-party C++ file was omitted or left awaiting refactoring to the new standards. Immutable generated data, the locked JavaScript checkout and third-party SDK sources were intentionally excluded.

## Verification

| Check | Evidence |
|---|---|
| Linux builds | GCC 11.4, Ninja, C++20, Debug and Release. Built all first-party targets with `-Wall -Wextra -Wpedantic -Wshadow -Werror`. No compiler warnings. Organic core also uses `-ffp-contract=off`. |
| Format and analysis | clang-format 13 dry-run with warnings as errors on all 27 files. clang-tidy 13 checked first-party translation units against the shared naming/braces policy. All checks passed. Fixture spellings were the only eleven local naming suppressions. SDK and system headers remain outside the review. |
| ASan and UBSan | Three headless CTest groups passed: N1 metric/seed/camera, native organic invariants, and all 27 canonical full generator results. Used Debug, address/undefined instrumentation, frame pointers and halt-on-error. |
| Leak detection | Sandboxed LeakSanitizer could not inspect threads under ptrace. Reran the native invariant executable and the SDL software lab capture of D/37 outside that restriction with leak detection enabled. Both exited successfully with no leak report. |
| Application behavior | Verified C/37 on hardware Vulkan and G/144 by live mouse/keyboard navigation. After resource encapsulation, the software N1 metric scene and H/37 draft captures were each byte-identical to their pre-refactor captures. All nine registered comparison images together reproduced the pre-refactor comparison PNG exactly. |
| Protected input | The N1 generated fixture has SHA-256 `368e3b0fc5fd2b55dcb6f31045feffaba93917e47f5efec2513bae29707fc105`. The SHA-256 of the unchanged organic manifest is `5774720b9d8142f1a5c177c2d26efab386ff513df487eb5c69e1e654b797d0e7`. No tracked files were changed in the reference checkout. |
| Full regression | Final Linux Debug **9/9**, Release **9/9**. Both ran all N1 tests, independent native organic assertions, four section comparisons, 27 planner comparisons, 27 complete approved SHA-256 comparisons and the 127-call extended oracle replay. |

The [N2 verification](N2-VERIFICATION.md) records intermediate comparisons, extended regressions, image comparisons and generation timings. Build and test instructions are in the [project README](../../foundry/GUIDE.md).

## Native Foundry follow-up

The metric scene now shares a single world-space foot-plate pivot between the rendered plate and its sockets. The case catalog names the paths, anchors and reservations in each input initializer. Header contracts distinguish camera fitting, regeneration and overlay changes, specify renderer state on successful draws, and explain how arch legs are counted at a shared crown.

Clang parsed the documentation comments with `-Wdocumentation -Werror=documentation` across the native translation units. The only first-party finding during the additional compiler checks was a shader-deleter parameter shadowing the graphics owner's shader member. Renaming the parameter cleared the diagnostic.

Linux Debug, Release and ASan/UBSan each passed all four native CTest entries. Project-wide clang-format and clang-tidy checks passed. Using the SDL software backend at 960 × 600, the metric fixture and the nine organic cases at seeds 7, 37 and 144 reproduced all 28 pre-change PNGs byte for byte.

## Remaining limits

The registration fixture and isolated case catalog remain application examples. Full level documents, local edit invalidation and caching projected scanlines belong to separate work. The laboratory redraws from cached metric rings when the camera changes. Its current scanline implementation is sufficient for inspection; production rendering still needs separate evaluation. Cross-platform floating-point behavior and Windows display/backend handling require the pending [Windows verification](WINDOWS-VERIFICATION.md). Doxygen contracts were reviewed in source; a published documentation site was outside this phase.

## N3A review

Reviewed the existing window loop, camera, renderer ownership, N2 lab and protected generator before integrating editing. The shared core owns typed level data, generation settings and the construction dependency cache. The editor owns command history, save points, selection, input prompts and preview gestures. A completed edit publishes a matched document and derived result. The parser keeps the source snapshot immutable and shares it across revisions. Serialization uses stable owners to preserve fields when records move. The shared diagnostic drawing code handles both the case laboratory and the level editor.

The review covered the code at the actual boundaries, including positive-down meters versus window coordinates, hit testing, guarded save/close, UTF-8 and UTF-16 conversion, localized rerolls, floating-point equality for reuse, root provenance and even-odd filling. The numerical stages document the 8 mm rounding tolerance, candidate reach, influence margins and bed stations. Input validation also handles a confirmed bed just wider than the minimum by clamping station indices before integer conversion. Header contracts describe borrowed results, authored ownership, failure behavior and exclusive timing measurements.

New regression coverage compares each generated structure down to guides, castings, graph edges and decisions, plus the complete live adapter output on five integrated inputs. The two imported fixture files retain their original serialized identifiers. The package headers, reference sources and protected fingerprints remain outside formatting. The [N3A verification report](N3A-VERIFICATION.md) records toolchain, test results, recording, measured latency and remaining limitations.

## N3B review

The shared renderer exposes a device-scoped owner, explicit appearance inputs, value-owned metric mesh data and an immutable structural input. The review traced teardown through SDL textures, samplers, transfer buffers, pipelines, the compositor and the device. A cached mesh retains its source object identity until eviction. Edits, selection and persistence stay in their existing owners. An analysis pass caught a structured-binding lambda capture unsupported by the project's Clang 13 tooling. Using named references preserves the same traversal.

Header contracts document units, frames, resource lifetimes, staging, cache keys and profiling boundaries. Implementation comments cover parity fill, source arc preservation, joint frames, thin webs, socket placement, cap transitions, map packing and numerical normal transformation. The review compared the C registration with the earlier N1 plate and traced the selected C art study through to its rolled metal section. The existing generator, oracle data and legacy sources retain their original identities. The [phase report](N3B-VERIFICATION.md) records functional evidence and artistic limits.

The performance review found a synchronous first-material stall, a per-frame membership allocation and submissions for invisible islands. The editor now shows the stencil silhouette while one worker decodes and uploads only required maps. Culling uses immutable union bounds. The active cache uses frame stamps, reusable scene storage, versioned resource ownership and budgeted offscreen eviction. Undo history retains transactional reservation before publication and grows its snapshot vector geometrically. This removes repeated linear moves on long sessions. The benchmark, worker teardown and interactive trace exercise these changes. Authored snapshot memory, large connected regeneration and fine-grained visibility remain workload-dependent limits.

### N5 review

Region authoring and command history belong to Foundry. The shared organization, infill selection and cross-building receiver tests use C++ value records and metric input. The reference comparison checks geometry and identities independent of window DPI, frame timing and the renderer. Stable historic field keys retain their original serialized Unicode spelling. Renderer instances alias immutable plans and own their residency tags while a cached GPU buffer exists. The workspace exposes recorded generation evidence to the inspector and defers transactions until after traversal of borrowed data. See the verification report for measured costs, parity scope and remaining artistic differences.

### N6 review

The workspace, selected owner inspector and region/field inspector share one set of focusable controls with per-option help. The organizer records eligible candidates while scoring them. The front end reads the evidence after selection and applies a transaction after visiting borrowed data. Header contracts identify metric coordinate conventions, lock scope, source-vertex provenance, archive lifetime and cached-target preconditions.

The naming and braces target runs Clang-Tidy 13 once per translation unit to isolate analyzer state. Named references replaced structured-binding captures that this tooling could not analyze reliably. The full native formatting and style targets passed.

The layout failure was reproducible when a header changed after preprocessing and before its object was written. Stable header edits propagated normally. The verification build wrapper detects a changing source tree and retries a clean build. Timing populations, coverage, compiler checks and remaining platform limitations are recorded in the [N6 verification](N6-VERIFICATION.md).

## N7A review

The land API owns immutable section meshes and publishes neutral collision separately. A metric height edit stages its horizontal component before replacing cached results. Window controls and SDL batches consume the resulting geometry. The existing UTF-8 owner decoder now serves both document readers. The protected casting source and regression fixtures retain their existing bytes.

The contact review found a flat buttress footprint on sloping land. Both terminal rows now incorporate the receiving polyline and its interior corners. A regression measures contact across the width of a sloping foot. Other checks cover adjacent section equality, clearance between close shelves, missing bearings, reservations, authored vertex order, strict cache reuse and equivalence to a fresh build. [Verification and code-quality results](N7A-VERIFICATION.md)

## N7C and N7D review

The shared terrain model owns authored walking segments, grounded decisions, local regeneration and immutable section envelopes. Neutral contact queries consume the original segments in metres. Foundry owns the camera, visual selection, scale proxy and local inspection sample. The GPU renderer reads published sections without changing collision or either generator. Depth scale has one shared definition for geometry inspection, GPU uniforms and Why? measurements. Source master art and runtime map registration have separate lifetimes. [Geometry contracts and measured limits](N7C-VERIFICATION.md) · [Material registration](GEOLOGY-MATERIALS.md)

One new mesh adapter converts geological surfaces to the existing paint vertex/batch representation. Industrial masking, building meshes and terrain faces require different input geometry. All three now reuse the same culling, device allocation, asynchronous map loading, bounded cache, explicit camera, shader lighting and compositor. Stable section keys keep a local sample attached after replacing the corresponding mesh. The GPU cache holds immutable shared source objects until eviction. Field help and the displayed owner, bearing and depth come from the active inspector state. The GPU and diagnostic paths each translate the same envelope to their own vertex layouts. Pixel coverage and section-boundary comparisons guard that remaining overlap.

Header review covered world and section coordinates, ownership, registration, the contact normal in +Y-down space and the profiling boundary. Implementation comments document periodic phase reduction, soil feathering, depth projection, light response, deferred map publication and draw order. First-party formatting and changed-unit naming/braces checks passed with the pinned tools. The native tests preserved original reference records. Full-HD tail latency on dense geology, wide-zoom pigment repetition and final artistic choices remain open. [Functional, sanitizer and industrial comparison results](N7D-VERIFICATION.md)

## Wind erosion revision

The new wind-erosion functions own metric morphology. The existing land planner owns roots, authored lines, candidate contacts, clearance, cache signatures and publication. Historic and revised studies share one deterministic noise implementation and one section tessellator. The stage encoder and GPU batching remain in the shared painter. The inspector owns input, local material samples and visual choices. The comparison probes use actual publication, material loading and window rendering.

The numerical review covered order of eroded intervals, slope-clamped contacts, signed cell indices, bounded stem widths, separate upper and lower roots, composition continuity and side-view material orientation. Tests exercise positive triangle orientation on thin stems across five interpretations and 64 seeds, local edits versus full reconstruction and phase registration. New public data documents units, ownership, channel reuse and cache identity. The first-party source format, naming and compiled shader checks are recorded alongside their actual results. [Review and limits](N7-REVISION-VERIFICATION.md)

## G2 geological stems

The pure metric curve sampler and vertical slab tessellator serve geometry clients independently of Foundry. The geological generator owns deterministic side proportions, receiver checks and local mesh publication. Both inspectors read authored routes from one terrain v1 decoder. The stem inspector reads its settings from the same JSON snapshot. UI and diagnostic projections borrow the cached result on the window thread. Changing the camera has no effect on the metric mesh. Separate tests cover exact authored inputs, positive mesh area, protected space, reversible method selection and decoded industrial pixels. [Geometry and ownership](G2-PARAMETRIC-STEMS.md) · [Verification](G2-VERIFICATION.md)
