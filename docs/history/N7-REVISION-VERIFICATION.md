# N7 wind-carved terrain revision

Foundry 0.13.0 opens the Wind-carved study in the native terrain inspector. Stages A–E cover grounded morphology, measured walking depth, geological composition, painterly materials and the shared renderer. The user rejected the earlier terrain appearances. Their technical baselines remain reproducible, and the new appearance awaits the user's decision. [Native comparison gallery](../../assets/history/n7-revision/GALLERY.md) · [Original captures](../../assets/history/n7-revision/ORIGINALS.md)

## From the first silhouette to the final bridge

Four rules competed on the same open lines, seed and camera. Open beds recovered the negative space visible in N7A. Subtractive scour cut through the outer toe but sometimes left a broad, dull web. A constructive network produced slim inclined ribs but repeated them too often. The selected hybrid keeps unbroken masses and includes a remnant only in a resistant bed. The technical gate covered exact walking vertices, protected volumes, contact witnesses, triangulation, deterministic reconstruction and local reuse before walking depth or pigment was added. [Stage A investigation](N7-REVISION-GEOMETRY.md)

The first textured crossing exposed a flat underside. Two resolved crowns now define the springs of an asymmetric arch. In the Branched witness fixture the 33 m crossing has stems 0.710 and 0.720 m wide at half height and contacts both rooted cliffs. On Needles, the 5.5 m upper shelf has a 0.384 m stem seated on the west cantilever. The 5.0 m main shoulder has a 0.390 m stem. These widths come from horizontal intersections with the final strips at half the crown-to-foot height. The deliberately unseated rift owner reports the missing receiver. [Needles witnesses](../../assets/history/n7-revision/selected/needles-contacts.txt) · [Rift witnesses](../../assets/history/n7-revision/selected/rift-contacts.txt)

A shared metric envelope limits the walking depth and keeps eroded tips nearly bare. A transverse face coordinate and existing vertex attributes carry folded beds, exposed rock, edge wear, soil retention and recessed walls through the same opaque pass. Golden sandstone, weathered stone and mineral beds use five registered pigments in different pairs. One new 1254 × 1254 source master was generated for the exposed face, then processed into registered 512 × 512 maps at 6.4 m scale. Source art and capture evidence are indexed separately. [Composition](N7-REVISION-COMPOSITION.md) · [Source and processing](../../assets/source/geology/PROVENANCE.md)

## Linux measurements

Measured on an Intel Core i5-5200U with Intel HD Graphics 5500 (Broadwell GT2), Mesa 23.2.1, Linux x64, GCC 11.4 Release, SDL 3.4.2 GPU/Vulkan. Frame runs render to 1920 × 1080, pan and zoom with a fixed station sequence and include command recording, submission, explicit profiling fence, compositing and return from presentation. The raw stream includes pending cold frames, local paint and light changes, and a height edit. Warm statistics use navigation frames after resource readiness with zero mesh builds. Percentiles use nearest rank. Screenshot encoding and initial authoritative land planning lie outside the frame timer.

The CPU timers distinguish map decode on the worker, metric render-data preparation, command encoding, driver submission and time blocked on the profiling fence. The device exposes no isolated Vulkan shader/texture/overdraw counters through this SDL interface. Presentation return excludes physical scanout. Comparison of identical geometry and output with separate versus packed roughness bounds the combined bandwidth and sampling effect. Closed opaque rock and a recessed wall each use their own visible strips. Through intervals emit no fragments. An industrial casting still uses its original stencil path. [N7D measurements and earlier sampling experiment](N7D-VERIFICATION.md)

| Camera | Warm frames | Median ms | p95 | p99 | Max | Visible objects / draws / triangles, median |
|---|---:|---:|---:|---:|---:|---:|
| Single exposed face | 107 | 12.53 | 14.40 | 15.07 | 15.10 | 2 / 4 / 948 |
| Reference, ten routes | 111 | 9.67 | 12.02 | 12.44 | 12.55 | 25 / 41 / 8692 |
| N7D deep camera | 109 | 10.31 | 12.46 | 13.08 | 14.55 | 3 / 6 / 1316 |
| Long bridge | 106 | 10.80 | 12.74 | 13.12 | 15.34 | 11 / 19 / 6542 |
| Shared fork | 110 | 10.19 | 13.11 | 14.05 | 14.51 | 12 / 17 / 3960 |
| Sheltered overlap | 108 | 13.62 | 15.64 | 16.86 | 18.73 | 6 / 11 / 3096 |
| 1.28 km bank | 109 | 10.27 | 12.43 | 13.96 | 14.16 | 5 / 10 / 3056 |
| Independent banks | 104 | 7.92 | 10.49 | 13.06 | 13.21 | 7 / 12 / 3342 |
| 50 platforms | 109 | 11.82 | 13.92 | 14.20 | 15.69 | 22 / 34 / 7344 |
| 150 connected shelves | 106 | 12.97 | 14.84 | 15.45 | 16.50 | 59 / 82 / 14123 |
| Distant sparse banks | 106 | 11.52 | 13.23 | 14.18 | 14.21 | 2 / 4 / 984 |
| Revised cliff face | 109 | 12.52 | 15.04 | 15.74 | 16.36 | 7 / 12 / 3736 |

The matched, separately built N7D reference had 113 warm frames, median 11.90 ms and p95 14.70 ms. The revised reference had 9.67 ms median and 12.02 ms p95. Its median command encoding, submission, fence wait and presentation return were 0.42, 0.20, 6.81 and 0.83 ms. The changed land covers a different number of pixels. The historic deep camera looks at much less revised rock, so the additional cliff-face camera measures an actual revised exposed wall. [Isolated N7D frame trace](../../assets/history/n7-revision/measurements/baseline-frame.csv) · [All revised frame distributions](../../assets/history/n7-revision/measurements/frames-summary.csv) · [Per-frame logs and RSS by workload](../../assets/history/n7-revision/measurements)

For 150 connected shelves the median was 12.97 ms, compared with the historical N7D 16.71 ms at this camera. The 0.13 m local edit cost 14.16 ms through scene rebuilding and 21.42 ms through presentation. It replaced five visible meshes. On the reference, the corresponding figures were 3.49 ms and 16.73 ms, with five replacements. On the long bank they were 2.97 ms and 13.31 ms with three replacements. Every light and local paint change across the twelve workloads rebuilt zero meshes. A working set with a newly visible pigment can still request a map on the worker.

The measured reference median leaves about 7.00 ms of a provisional 16.67 ms frame interval and already exceeds an 8.33 ms interval. The sheltered overlap reached 18.73 ms. Minimum hardware, input-to-display delay, other game systems and sustained game throughput remain unverified. The camera sweep, explicit fence and render-only target bound this comparison.

### What the material optimization changed

Packing roughness reduced three resident geological registrations, including mipmaps, from 12,582,900 to 8,388,600 bytes, a one-third reduction. Four texture bindings now cover two fully registered geological materials. All ten native controls across the level and face, including individual channels and the lit result, matched byte for byte in decoded RGBA. Draw and vertex counts at each camera also matched. The two trials per layout in ABBA order yielded reference medians of 9.88 and 10.39 ms separate, 10.20 and 10.51 ms packed. The exposed face gave 13.16 and 15.42 ms separate, 15.60 and 14.72 ms packed. The overlapping results support the memory reduction and equivalent pixels. They do not establish a frame-time speedup from packing alone. The 12-scene comparison includes the effects of revised morphology and composition on visible work. [Packing trials](../../assets/history/n7-revision/measurements/packing/packing.csv) · [Exact pixel controls](../../assets/history/n7-revision/measurements/packing/pixels.csv)

A second complete/base comparison used the same native camera, two materials and registered relief. At the close face the base medians were 11.37 and 12.15 ms, and complete medians were 12.95 and 14.01 ms. Base emitted two median draws, complete four including sediment. At the reference, base gave 8.06 and 9.07 ms with 25 draws, complete 9.57 and 8.53 ms with 41 draws. This measures the combined cost of geological shading and the added visible soil batch. It cannot isolate each shader instruction or texel fetch. [Complete/base distributions and source traces](../../assets/history/n7-revision/measurements/composition-summary.csv)

### Authoritative generation and local edits

Each workload has 101 fresh constructions and 101 paired single-height edits with a stable seed. The geometry probe always uses Mixed, including the rift and needle fixtures. The rendered bridge and junction rows above use their named interpretation. Geometry timing ends before diagnostic vertex projection. Independent and sparse examples report reuse only inside the affected component. Other components keep their published identity.

| Workload, Mixed geometry | Cold median / p95 / p99 / max ms | Local edit median / p95 / p99 / max ms | Sections rebuilt / reused, median |
|---|---:|---:|---:|
| Reference, ten routes | 1.25 / 1.95 / 2.05 / 2.27 | 0.70 / 1.13 / 1.40 / 2.20 | 4 / 14 |
| Long bridge | 1.04 / 1.57 / 2.03 / 2.18 | 0.46 / 0.73 / 1.33 / 1.52 | 4 / 13 |
| Shared fork | 0.80 / 1.27 / 1.66 / 1.78 | 0.56 / 1.00 / 1.28 / 1.34 | 7 / 6 |
| 1.28 km bank | 8.98 / 10.80 / 11.66 / 12.28 | 0.87 / 1.35 / 1.80 / 1.86 | 3 / 157 |
| Independent banks | 5.69 / 7.06 / 7.41 / 7.47 | 0.15 / 0.19 / 0.31 / 0.44 | 2 / 0 |
| 50 platforms | 3.91 / 5.01 / 5.54 / 5.82 | 1.00 / 1.32 / 2.05 / 2.12 | 4 / 98 |
| 150 connected shelves | 20.53 / 29.33 / 31.62 / 32.29 | 5.13 / 8.06 / 9.59 / 9.67 | 8 / 234 |
| Distant sparse banks | 4.11 / 7.83 / 14.01 / 14.19 | 0.08 / 0.16 / 0.18 / 0.19 | 2 / 0 |

On the reference, median cold contour preparation took 0.280 ms, bounded erosion evaluation 0.089 ms, mesh emission 0.071 ms, depth preparation 0.225 ms and contact planning 0.391 ms. Input validation took 0.039 ms and final joint checks took 0.025 ms. On 150 connected shelves, the largest cold stage was contact search and candidate support construction at 14.70 ms, followed by contour preparation at 2.16 ms and walking depth at 1.75 ms. Local erosion evaluation there took 0.026 ms. Dominant edit costs were support work at 2.21 ms and component planning at 1.97 ms. Per-stage medians come from separate sample distributions. Resource estimates include 288,176 bytes of retained reference mesh capacity and 2,718,216 bytes on the 150-shelf workload. [All CPU distributions and counts](../../assets/history/n7-revision/measurements/geometry-summary.csv) · [Raw connected construction and edits](../../assets/history/n7-revision/measurements/geometry-connected.csv.gz)

The reference reached its first fully painted frame after 239.46 ms measured from the start of the frame benchmark, after initial land generation. Its largest worker decode and upload timing entries were 175.28 and 24.30 ms. Erosion and face tessellation run on changed sections. The UV/paint preparation entry on the reference height edit was 0.55 ms. Asynchronous decode and host fence intervals can overlap other work. The reference process peaked at 79,352 KiB RSS including the driver. Its vertex buffers reached 1,043,040 bytes and the fourth resident pigment raised map storage to 11,184,800 bytes. Shared colour and stencil targets occupy 16,588,800 bytes plus 8,294,400 bytes for the Full HD benchmark colour target. Device allocation padding, staging peaks and physical VRAM residency were unavailable. [Reference frame log](../../assets/history/n7-revision/measurements/frames-reference.csv.gz) · [Peak RSS](../../assets/history/n7-revision/measurements/frames-reference.rss-kib)

## Verification and acceptance

The complete Linux suites passed 19/19 in Debug and 19/19 in Release. After adding the two-spring arch regression, the targeted suites passed again in both builds. All three final terrain/material tests passed AddressSanitizer with leak detection and UndefinedBehaviorSanitizer. The warning-as-error builds, project-wide clang-format, configured clang-tidy naming/braces checks on all 13 changed C++ implementation and test units, and Python tool syntax checks passed. Reformatting the shared shader produced byte-identical industrial and geological SPIR-V. [CTest transcripts](../../assets/history/n7-revision/measurements/verification.txt)

The 24 source/registered-asset checksums and all 15 immutable terrain-reference checksums passed. The neutral fixture has ten owners and 37 original vertices. The sweep exercises five interpretations and 64 seeds for rooted sections and positive thin-stem triangle orientation. A separate crossing regression probes the body 2 m below each spring and confirms an open centre at the same depth. The three named seeds also cover reordered owners, contacts on both meshes, consistent section edges and local edit equivalence against a fresh reconstruction. Industrial tests cover all 27 approved organic fingerprints, all 60 locked architectural cases, the recorded editing and level-document workflow, and the integrated N6.1 spatial survey. [Immutable reference digest list](../../assets/history/n7a/reference-sha256.txt) · [Material digest list](../../assets/source/geology/SHA256SUMS)

All 20 industrial native RGBA captures matched N7D exactly. Four paired workload runs each produced 707 frame records. For every matched frame, visible objects, draws, vertices, partition tests, mesh builds, map uploads and the tracked resource sizes agreed. Warm medians spanned 3.13–3.20 ms before and 3.09–3.24 ms after. [Industrial pixel digests](../../assets/history/n7-revision/measurements/industrial/pixels.csv) · [Industrial timing and work controls](../../assets/history/n7-revision/measurements/industrial/paired-summary.csv)

Coverage matched the neutral silhouette at every tested pixel on the fork and crossing. On the cavern one raster-edge tie differed among 618,258 covered pixels. The new recess stage changed 305,249 pixels in the cavern and zero on the exposed cape with no backed recess. In a 357,525-pixel close-face mask, independently flattening pigment, normal, height and roughness changed 357,267, 321,751, 306,138 and 235,727 pixels respectively. Each substitution uses the same registered coordinates and the same light. The interactive inspector also restored the original canvas after changing formation, local pigment, preview light and composition by keyboard. [Coverage and stage deltas](../../assets/history/n7-revision/measurements/gallery-pixels.csv) · [Channel substitutions](../../assets/history/n7-revision/measurements/channel-contributions.csv) · [Native inspector](../../assets/history/n7-revision/inspector/controls.png)

The backend shares one painter, resource cache, culling path, texture worker and light model. The geological specialization binds two maps per material, with linear roughness in the alpha of the sRGB pigment and normal plus height in a linear texture. Industrial registration and masking retain three maps. Geometry generation and collision are CPU-only. Camera, resize and preview controls consume immutable world geometry. Target resize can reallocate display resources. Material jobs publish immutable catalog entries by material ID. A late map cannot replace the authored geometry or local material choice. Stable section identities retain unaffected GPU meshes across a height edit. [Architecture review](ARCHITECTURE.md) · [Code-quality review](CODE-QUALITY-REVIEW.md)

| Reference | Result for this revision |
|---|---|
| T01 · walking input | Verified. Ten native open polylines and 37 vertices correspond exactly to the metric conversion of the authored reference. |
| T02 · alternative relief | Verified in geometry. All five interpretations preserve the routes. Four experimental erosion rules can be compared. Visual preference is pending. |
| T03 · real gaps | Both discontinuities retain independent endpoints with no generated walk segment. Controller collision still needs engine integration. |
| T04 · high platforms | Verified. Per-owner grounding witnesses and measured half-height widths are available for thin, inclined and shared stems. |
| T05 · multilevel routes | Reserved volume and overhead clearance pass for overlapping routes. Character passage and jumps remain pending. |
| T06 · openings and bridges | Verified neutral through openings, backed hollows and independently rooted span. Traversal with the actual controller remains pending. |
| T07 · continuity | Shared body stations, envelope boundaries and registered material phase pass. Perceived brush repetition remains open for review. |
| T08 · side-on camera | Verified in the orthographic Foundry viewport. Final runtime camera remains pending. |
| T09 · foot contact | The 1.75 m inspection figure stands on the authored line. Animated feet and real controller movement remain pending. |
| T10 · adjustable depth | Off, minimal, moderate and adaptive affect presentation independently of collision. The gallery pairs clean and diagnostic captures. |
| T11 · painting | Three native treatments are available at matched scales. Previous art was rejected. User approval of the revised treatment is pending. |
| T12 · vegetation | Deferred to the independent vegetation system. |
| T13 · light | Explicit left, right and front lights and four map substitutions verified. Broader light intensities and artistic response remain open. |
| T14 · distance and scale | The 1.28 km bank and sparse banks retain local sections and metric registration. Perceived long-distance repetition remains open. |
| T15 · grounded scope | Verified. Every realized elevated formation has a chain to a root. Unsupported intent stays explicit. |

## Decisions, limits and next review

The hybrid rule, local wavelengths, arch rise cap of 3.85 m, sediment retention coefficients, face pigment, three palettes and initial inspector defaults are implementation and review choices. A vertical cut supports at most one internal rock rib. Authored straight walking tops stay straight. Some isolated high shelves still read as pedestals and some cliff rims taper sharply. Brush marks recur at broad zoom. Inspection screenshots show a side-view scale proxy and manual lights. The existing engine, protagonist, wall jumps, ledge hangs and final game frame budget still require separate verification.

The recommended next decision is the user's independent review of the silhouettes at Needles and Rift, followed by the same geometry under the three paints. If accepted, a separately authorized N7E can connect route selection, undo/redo and saved local overrides to the level document. Windows x64 remains pending under the existing checklist. The controller and animation review belongs to engine integration. This delivery stops at the combined N7 revision. [Windows checklist](WINDOWS-VERIFICATION.md)

## Reproduction

Run from the Native root. The baseline argument for visual controls is a separately built e24c36a Foundry with its own sibling assets. The packing control uses e43a58e and its registered maps. Use the retained Stage A commit when reproducing the original four experimental silhouettes before bridge refinement.

```sh
cmake --build --preset linux-release -j2
ctest --preset linux-release --output-on-failure -j2
./build/linux-release/foundry --terrain-file assets/terrain/rift.json --formation bridges --focus 0 2 44
python3 tools/windBench.py geometry
python3 tools/windBench.py frames
python3 tools/windBench.py composition
python3 tools/windGallery.py selected --baseline /path/to/N7D/foundry
python3 tools/windGallery.py depth --baseline /path/to/N7D/foundry
python3 tools/windGallery.py composition
python3 tools/windGallery.py paint --baseline /path/to/N7D/foundry
python3 tools/checkWindGallery.py
python3 tools/verifyGeologyChannels.py --study wind
python3 tools/terrainWindow.py docs/n7-revision/inspector --nested --case wind
python3 tools/windPacking.py /path/to/e43a58e/foundry build/linux-release/foundry docs/n7-revision/measurements/packing
python3 tools/compareIndustrialTerrain.py /path/to/N7D/backend_probe build/linux-release/backend_probe docs/n7-revision/measurements/industrial --samples 30 --images
```
