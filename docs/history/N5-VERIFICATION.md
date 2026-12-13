# N5 · Functional industrial architecture

## 1–3. Reference revision and architectural recovery

Kovnica main ends at `11a1acfaef16ef4816ae8a87f8e79a50e2df77b1`, the revision locked in MIGRATION. The baseline is space 3.2, structure 4.2 and architectural generator `industrija-1.3` (Phase 4.6.1). Earlier industrial generators produced a separate facade per annotation. The historic before/after gallery shows why the distinction matters. The improved hall retains multiple playable galleries behind a single envelope. A nested workshop borrows its parent's frame, neighboring workshops and stores hang one dividing boundary and a partially overlapping pair gets two recorded conflicts. Atrium wings frame a real sky opening. The bed or confirmed deck determines whether the proposed roof can exist.

| Reference source | Recovered responsibility |
| --- | --- |
| `izvor/organic-level.js`, `spatial-design.js`, `spatial-volumes.js` | Metric region fitting, intent inheritance, layer, confirmed bearings, empty-space constraints |
| `eksperiment/interaktivno/cjeline.js` | Primary island membership, build status, anchors and deterministic seeds |
| `eksperiment/organika/organization.js` | Same-plane containment, shared volumes, functional candidate ranking, partitions and sightlines |
| `eksperiment/organika/buildings.js` | Local receiving decks, load-tested roof sections, window profile and seat, field corrections |
| `building-paint.js`, `hall.js`, `hall-materials.js`, `asset-library.js` | Depth projection and order, painterly material registration, reveals and transmission |
| `provjere/prostori-4-6-1.cjs`, `organizacija-4-6-1.cjs` | Ten original documents, decisions and visual regression scenarios |

The immutable gallery and R01–R08 were inspected alongside source. Only primary organic structure has the user's final 10/10 approval. Architectural composition and material art remain subject to review.

## Reproducing the comparison

Run `node tools/architecture-reference.cjs /tmp/n5-reference` with Node 24 beside the locked Kovnica checkout. The oracle reads committed Git objects, substitutes only the final unused contour-flattening output, and records actual roof, floor, bearing IDs, outlines, rim samples, field ownership, purpose, target, mount, dividers and decision multiplicity. Primary contour fingerprints are verified separately by the original organic tests. Native builds and runtime do not need Node or the legacy repository. The committed JSON contains ten original shapes at three seeds, 24 deterministic variations in dimensions, deck slope and adjacency, five use/depth/constraint cases and one positive connection between separate envelopes. The reference timing reported by the original 4.6.1 measurements was 267.2 ms median and 347.4 ms p95 over twelve pointer releases through settled browser output. The workloads and presentation boundaries differ from the native measurements.


## 4–7. Migration, observed improvements and remaining differences

The shared CPU planner resolves effective spaces and conflicts before constructing volumes. A volume supplies supported roof runs, existing decks, real trunk axes, candidate facade fields and requests for shared or nested partitions. Every accepted field retains its UTF-16 key, owner, purpose, selected rule, roots, mount, target, depth and metric outline. The native editor and renderer consume those results. The runtime entry point still performs its existing startup task. [Shared data contract](../../riotEngine/procgen/architecture/include/riot/procgen/architecture/architecture.hpp) · [Organization](../../riotEngine/procgen/architecture/src/organization.cpp) · [Infill](../../riotEngine/procgen/architecture/src/infill.cpp)

The first migrated baseline matched all 59 initial locked examples. The completed regression also compares the two ends of a real connecting gallery, their shared roots and their receiving decks. Across the 60 cases the suite compares building count and identity, floors, roofs, roots, divider IDs, field ownership, mount, role, reason, target, outlines, rim samples and decision multiplicity. Number comparison permits an absolute difference below 1e-8. This compares source-equivalent organization and metric evidence. A field's full image, artistic quality and every possible level are outside the meaning of that count. [Locked cases](../../riotEngine/tests/fixtures/architecture.json) · [Comparator](../../riotEngine/tests/architectureTests.cpp)

| Observed baseline issue | Change and evidence |
| --- | --- |
| Flat, independently painted strips broke the trim at arch joints. | Continuous mitred lands follow the aperture and seat, with longitudinal UV and cross-profile slope. The wall still has a genuine hole. [Same-camera close comparison](../../assets/history/n5/aperture-comparison.webp) |
| Moving between two buildings required proof that the connecting deck reached both envelopes. | The planner checks the built crossing and shared physical root at each end. Close, aligned receiving landings carry the metric overlap. The entrance cuts through the envelope and approved casting clips the splice and its registered end fittings. [Connection](../../assets/history/n5/connection-clean.webp) · [Inspection](../../assets/history/n5/connection-diagnostic.webp) · [Landing detail](../../assets/history/n5/connection-close.webp) |
| Field edits replaced both facade buffers in the yard and the two-depth complex. | Rooms use the actual region/deck dependency interval and identical envelopes keep their buffer identities. Editing one field now uploads one facade and rebuilds zero primary castings or roofs in all three measured cases. [Before](../../assets/history/n5/fullhd-baseline.csv.gz) · [After](../../assets/history/n5/fullhd-final.csv.gz) |
| In the two-plane UI capture, the nearest of two identical footprints obscured selection of the rear room. | Shift+click now cycles those owners and permits direct movement/resizing or Why inspection of the chosen one. [Rear-room inspection](../../assets/history/n5/rear-diagnostic.webp) · [Saved resize and Undo](../../assets/history/n5/depth-selection.log) |
| A single region can request the same open shaft as both a function and a constraint. | The planner collapses both requests by source ID before roof generation. A regression checks one recorded cut and intact gameplay geometry. [Shaft](../../assets/history/n5/shaft-diagnostic.webp) |

Native composition reproduces the decisions that matter to play. Multiple galleries stay inside a continuous hall, the nested workshop borrows the hall, adjacency generates one boundary, the atrium keeps an open middle and conflicting marks retain both diagnostics. The largest visual difference at gameplay scale is the dark view through glass against the neutral canvas. The exposed metal, shallow reveal shading and broad solid storage panel still merit artistic review. Compare the reference and native images at the same scale before judging their silhouettes. [Gameplay comparisons](../../assets/history/n5/reference-comparison.webp) · [Workshop at close inspection](../../assets/history/n5/workshop-close.webp)

## 8–10. Functional spaces, bearings and actual selection rules

All distances below are metres. X increases right and Y down. Sorted region area and stable UTF-16 ID determine traversal. The nearest strictly enclosing authored area supplies inherited use/openness/layer. Optional fitting moves each edge at most 0.5 m to a relevant authored front surface, with the smaller coordinate winning an equal-distance tie. Invalid narrow fits fall back to the authored extent. Hierarchy, contact and partial-overlap comparisons use 0.025 m. Same-depth partial overlaps block both owners. A room less than 2 m wide or high remains unresolved.

| Authored intent | Effective organization |
| --- | --- |
| Auto / exterior / explicitly open | Exposed structure. No envelope by default. Explicit sky can reserve space through higher floors. |
| Passage / covered | Supported sloping cover with open sides. A nested covered area can share the enclosing volume. |
| Service / semi-enclosed work | Sloped working bay. Occupied routes and continuous framing determine usable fields. |
| Room / workshop | Protected working volume. A nested room can attach its partition to two continuous host columns. |
| Storage | Protected volume. Solid wall outranks a window except at a qualifying access crossing or a valid explicit correction. |
| Hall | Arched span enclosing multiple route elevations. Internal platforms do not subdivide it into stacked rooms. |
| Tower / wing | Roof over the highest occupied crown with a 0.45 m side allowance. Cantilevers remain exposed. |
| Atrium | Side spans occupy 29% on either side. The middle 42% stays exposed to sky. |

The planner separates a reservation on the gameplay plane from an explicitly open sky. Only the latter extends upward to cut a roof. A reserved background span removes intersecting envelope candidates. Reservations leave a 1.5 m allowance for feet and returns. Surviving roof spans need at least 2 m. A foreground intent receives a diagnostic. There is no collision or movement volume implicit in these visual choices. Future environmental simulation can consume the effective profile, target, layer and occupancy independently.

A physical mounting point, confirmed bed, surveyed rock/soil, supported slab or validated module socket can bear a roof. Surveyed slab/barrier undersides must meet a rooted face within 0.025 m and support both sides of the centre. Where a room has no direct bearing, a built deck overlapping by at least 1 m can receive identifiable seats 0.35 m inside its extents, within 0.8 m of the requested bottom. The secondary 4.2 frame must actually build. Only its accepted roots reach the output. The planner prefers shared deck roots where feasible and checks the final casing against reservations. Runs longer than 100 m can split between real bearing stations. Failure leaves the area unbuilt with a recorded reason. A background wall, ground datum or visual overlap supplies no anchor.

Adjacent hall/workshop/storage rooms can share a roof when the eaves, floor and contacting side match within 0.025 m on one plane. The hanging boundary stops at least 2.1 m above a crossing landing. A nested divider requires two actual host trunks continuous over its requested height, allowing 0.1 m at the bottom. An interbuilding gallery must cross both facing side planes strictly inside its horizontal length, below the roof by more than the canonical 1.75 m height and above or on the floor. A shared primary bearing proves each contact. An optional lap requires a receiving tip within 0.24 m, overlap of at least 0.25 m and less than 0.75 m vertical separation over every breakpoint. [Connection checks](../../riotEngine/procgen/architecture/src/connections.cpp)

| Field candidate | Eligibility | Source score |
| --- | --- | ---: |
| Open | Covered passage sides | 10 |
| Solid | Non-covered field | Storage 9, other uses 3 |
| Glass | Non-covered field at least 2.1 m wide and 3.2 m high | Storage 2, other uses 8 |
| Portal | Same opening clearance plus an actual entrance crossing or an explicit portal request | 10 |
| Niche | Same opening clearance and an explicit niche request | 10 |

Skip spans narrower than 0.4 m or no more than 0.3 m high. The highest eligible score wins. A crossing must continue across the boundary and clear the head by more than 2.15 m. Corrections filter eligible candidates, including refusal when the opening no longer fits. An unmatched persistent key remains inspectable. These are migrated rules. N5 adds native locality and inspection metadata without adding a seed-dependent score. Local variation shapes an acceptable crown, recess or roof pitch. There is no automatic ventilation category or randomized sequence of windows.

## 11–12. Depth, material registration and renderer integration

| Geometry | Location behind gameplay |
| --- | --- |
| Nearest enclosure frame / wall | 1.25 m / 4 m |
| Authored rear architecture / deeper background | Add 5 m / 10 m respectively |
| Interior partition | 0.65 m behind its frame |
| Inset glass or niche back | 0.48–1.08 m behind the wall |

Projection uses the metric factor `27 / (27 + depth)` about the building's bearing-derived eye. The camera acts afterward. Independent roofs, returns and secondary divisions retain their own relationship to the wall. A pane faces exterior or a real deeper volume tested against the opening centre. A portal has a through opening, a niche has a backing, and the pane uses sampled transmission. None alters the playable tread. [Shared mesh preparation](../../riotEngine/render/src/facadeMesh.cpp) · [Material registration](../../assets/materials/catalog.json)

M07 hall wall (700 × 1000 px, 1.12 × 1.60 m), M08 reveal (1024 × 512 px, 0.80 × 0.40 m) and M10 plinth (1540 × 480 px, 3.08 × 0.96 m) use their original albedo. The registered C steel, brass, spring, glass, band and rivet supply their available channels, sockets and repetition rules. The source checker verifies all 44 native PNG files byte for byte. The single shared shader samples material response, painted normals, height, roughness, masks and transmission where available. Back-to-front SDL GPU assembly, stencil, alpha, viewport culling, draw batching, material residency and warm-buffer reuse remain in the production pass. Normal editing submits asynchronously.

## 13–18. Using Foundry and inspecting the evidence

Draw the gameplay treads with **Surface**, commit each with Enter, and establish actual supports. Drag with **Region** to mark a functional space. **Select** picks the region. Drag the interior to move, an edge to change one dimension, and a corner to change both. Shift+click cycles all authored spaces under the pointer, including rooms sharing an exact footprint on different planes. Use the inspector to choose function, openness, depth, snapping or a reservation. Clear a selected region with Delete. Undo/Redo covers these edits. Choose **Why?**, select a field and inspect its owner, stable key, candidate clearance, crossing, receiving space, mount, roots and decision. A local **Field** correction can return to **Auto**. Individual menu choices have English help. Save preserves the authored document and extensions. Reopen derives the architecture and does not serialize meshes.

The window recording starts with an empty Foundry document. It includes two sloping galleries, their supports, nested region creation, a resize, Undo/Redo, a detached third tread and a second building. Each checkpoint was saved through the editor. The recording has 60 frames at 720 × 432. Still captures are 1200 × 720. [Recording](../../assets/history/n5/creation.webp) · [First hall](../../assets/levels/recorded/sloping-hall.foundry.json) · [Nested yard](../../assets/levels/recorded/nested-yard.foundry.json) · [Independent yard](../../assets/levels/recorded/bearing-yard.foundry.json) · [Final canvas](../../assets/history/n5/original-clean.webp) · [Why?](../../assets/history/n5/original-inspection.webp) · [Actual edit trace](../../assets/history/n5/workspace-edits.log)

The matched reference comparison uses the ten original 4.6.1 level documents, seed 37 and the gallery's 900 × 560 camera. Close captures use 2.6× the gallery zoom. The source gallery includes its painted environment and foundation strip. The native comparison keeps the neutral background and available geometry visible. Both use the registered painterly surfaces and an upper-left preview light. CPU brush compositing and GPU normal/height response differ. The sheet is resized for browsing. The raw images can be reproduced with the commands below. [JavaScript and native baseline](../../assets/history/n5/baseline-comparison.webp) · [JavaScript and improved native](../../assets/history/n5/reference-comparison.webp) · [Baseline and improved aperture](../../assets/history/n5/aperture-comparison.webp)

| Native Foundry scenario | Clean canvas | Diagnostic |
| --- | --- | --- |
| Unsupported authored platform | [View](../../assets/history/n5/unsupported-clean.webp) | [Inspect](../../assets/history/n5/unsupported-diagnostic.webp) |
| Supported exposed platform | [View](../../assets/history/n5/01-platforma-37-clean.webp) | [Inspect](../../assets/history/n5/01-platforma-37-diagnostic.webp) |
| Open galleries at different elevations | [View](../../assets/history/n5/02-etaze-37-clean.webp) | [Inspect](../../assets/history/n5/02-etaze-37-diagnostic.webp) |
| Sloping bridge | [View](../../assets/history/n5/03-most-37-clean.webp) | [Inspect](../../assets/history/n5/03-most-37-diagnostic.webp) |
| Covered passage | [View](../../assets/history/n5/passage-clean.webp) | [Inspect](../../assets/history/n5/passage-diagnostic.webp) |
| Tall hall with multiple galleries | [View](../../assets/history/n5/04-hala-37-clean.webp) | [Inspect](../../assets/history/n5/04-hala-37-diagnostic.webp) |
| Tower with exposed projection | [View](../../assets/history/n5/05-toranj-37-clean.webp) | [Inspect](../../assets/history/n5/05-toranj-37-diagnostic.webp) |
| Open-to-sky atrium | [View](../../assets/history/n5/06-atrij-37-clean.webp) | [Inspect](../../assets/history/n5/06-atrij-37-diagnostic.webp) |
| Workshop nested in the hall | [View](../../assets/history/n5/07-radionica-37-clean.webp) | [Inspect](../../assets/history/n5/07-radionica-37-diagnostic.webp) |
| Neighbors sharing one divider | [View](../../assets/history/n5/08-susjedi-37-clean.webp) | [Inspect](../../assets/history/n5/08-susjedi-37-diagnostic.webp) |
| Partially overlapping regions | [View](../../assets/history/n5/09-preklop-37-clean.webp) | [Inspect](../../assets/history/n5/09-preklop-37-diagnostic.webp) |
| Asymmetric industrial wing | [View](../../assets/history/n5/10-krilo-37-clean.webp) | [Inspect](../../assets/history/n5/10-krilo-37-diagnostic.webp) |
| Independent structures with local editing | [View](../../assets/history/n5/independent-clean.webp) | [Inspect](../../assets/history/n5/independent-diagnostic.webp) |
| Boundary with no physical seat | [View](../../assets/history/n5/unseated-clean.webp) | [Inspect](../../assets/history/n5/unseated-diagnostic.webp) |
| Environmental sky through internal levels | [View](../../assets/history/n5/sky-clean.webp) | [Inspect](../../assets/history/n5/sky-diagnostic.webp) |
| Explicitly protected vertical gameplay route | [View](../../assets/history/n5/shaft-clean.webp) | [Inspect](../../assets/history/n5/shaft-diagnostic.webp) |
| Front and deeper architecture | [View](../../assets/history/n5/rear-clean.webp) | [Inspect](../../assets/history/n5/rear-diagnostic.webp) |
| Shared-root interbuilding connection | [View](../../assets/history/n5/connection-clean.webp) | [Inspect](../../assets/history/n5/connection-diagnostic.webp) |

Open platforms have no architectural owner to inspect. Their diagnostic is attached to the route. The clean workspace retains its normal metric grid and may show an unsupported authored guide for repair. The matched-camera render isolates painted surfaces. Full-resolution lossless examples show the hall and both depth planes without the editor chrome. [Hall](../../assets/history/n5/hall-render.webp) · [Two depths](../../assets/history/n5/two-depth-render.webp)

| Artistic reference | Observation at gameplay and inspection scales |
| --- | --- |
| [R01 flat](../../../Kovnica/references/R01_MASTER_FLAT.png) / [R02 curved](../../../Kovnica/references/R02_MASTER_CURVED.png) | The bearing rhythm, junction silhouettes and continuous organic openings survive. Broad front-facing brass is more uniform than the reference paintings. |
| [R03 open structure](../../../Kovnica/references/R03_OPEN_STRUCTURE.png) | Bare bridges and stacked galleries preserve negative space. Short treads remain readable at the canonical 1.75 m reference height. |
| [R04 vertical tower](../../../Kovnica/references/R04_VERTICAL_TOWER.png) | Only a physically accepted occupied crown receives a roof. An unsupported example retains its exposed upper projection. |
| [R05A open hall](../../../Kovnica/references/R05A_HALL_OPEN_SPAN.png) / [R05B central support](../../../Kovnica/references/R05B_HALL_CENTRAL_SUPPORT.png) | One roof spans the playable galleries, and actual column stations determine the fields. A central support remains distinguishable, although dense glazing competes with thin internal treads at small scale. |
| [R06 variable slope bridge](../../../Kovnica/references/R06_VARIABLE_SLOPE_BRIDGE.png) | Sloping bearing geometry remains continuous. Both the open span and the small under-tread silhouette are visible. |
| [R07 connected complex](../../../Kovnica/references/R07_CONNECTED_COMPLEX.png) | Neighboring volumes share a boundary and a real connecting deck opens both envelopes. This establishes physical continuity. The storage bay still has a broad area of relatively flat material. |
| [R08 asymmetric complex](../../../Kovnica/references/R08_ASYMMETRIC_COMPLEX.png) | The raised wing clusters enclosure around its occupied crown and keeps its long arm exposed. The neutral backdrop makes silhouette inspection easy but reduces glass/metal contrast. |

## 19. Regression and compatibility verification

Pure tests reconstruct 60 locked architectural cases, all 27 approved structural fingerprints and earlier extended level/organic cases. Editor tests exercise save/reopen, stable IDs, region transforms, overrides, unsupported versions, shared roof reuse, local reroll, undo and redo. Version 3 with space 3.2 and industry 1.3 enables the organizer. Untouched extension fields retain their source spelling. Older industry tags and unsupported correction data retain their original representation. Camera, DPI, selection and preview lighting remain external to the procedural inputs. On the same Intel device the optimized layout and source draw order produced identical decoded RGB at all 14,112,000 pixel positions across 28 frames (14 documents, two scales). That includes the profile of the connected landing and both depth planes. [Per-frame pixel checks](../../assets/history/n5/gpu-comparison.csv) [Editor tests](../../foundry/tests/levelEditorTests.cpp) · [Historic structural gate](N2-VERIFICATION.md)

## 20–21. Full HD performance and memory

Tests ran on Intel HD Graphics 5500 (Broadwell GT2), Mesa 23.2.1, SDL 3.4.2, Linux X11/Vulkan. Each row uses one cold frame, then 120 frames of controlled camera motion including twenty local field edits. The disabled control clears architectural intent while preserving primary geometry. Times span document update when required, draw preparation, profiled completion and the return from SDL presentation. The GPU is explicitly drained for attribution in this probe. The live editor uses its normal asynchronous workflow. Percentiles use nearest rank and the median averages the middle two. [Raw baseline frames](../../assets/history/n5/fullhd-baseline.csv.gz) · [Raw optimized frames](../../assets/history/n5/fullhd-final.csv.gz) · [Distributions for every stage and counter](../../assets/history/n5/distributions.csv) · [Existing N4 benchmarks](N4-VERIFICATION.md)

| 1920 × 1080, milliseconds | Median | p95 | p99 | Maximum |
| --- | ---: | ---: | ---: | ---: |
| Nested workshop, primary only | 6.570 | 7.409 | 7.787 | 8.924 |
| Nested workshop, architecture | 12.863 | 19.944 | 22.938 | 24.136 |
| Independent yard, primary only | 6.101 | 6.988 | 7.807 | 10.443 |
| Independent yard, architecture | 10.720 | 12.545 | 13.355 | 14.092 |
| Two-depth complex, primary only | 9.578 | 10.825 | 11.060 | 11.500 |
| Two-depth complex, architecture | 19.409 | 23.015 | 23.857 | 25.269 |

| Architecture enabled, median over 20 local edits (ms) | Workshop | Yard | Two depths |
| --- | ---: | ---: | ---: |
| Spatial / organization | .040 / .020 | .028 / .014 | .040 / .033 |
| Attachment / secondary roof generation | .217 / 0 | .092 / 0 | .255 / 0 |
| Infill / boundaries and sightlines | .235 / .014 | .059 / .008 | .270 / .019 |
| Complete document update | .908 | .569 | 1.324 |
| UV and geometry / layout / upload | 3.498 / 1.630 / 1.004 | .394 / .175 / 1.081 | .689 / .172 / .963 |
| Complete edit frame before / after | 19.164 / 18.162 | 17.032 / 11.784 | 29.194 / 20.598 |
| Maximum optimized edit frame | 24.136 | 13.355 | 25.269 |

All 20 edits in the independent yard regenerate one site and reuse the other. Every edit in these workloads retains the primary casting and secondary roof. Before optimization the yard and two-depth setups uploaded a second facade. The final counter is one. Total times include overhead beyond isolated stage sums. The sample of 20 edits per case supports a median and a maximum, with limited precision in its tail.

An independent clean-build run repeated all 726 frames after testing ended. Architecture-enabled warm frame medians were 12.799, 10.380 and 19.167 ms for the workshop, yard and two-depth complex. Their edit medians were 18.057, 11.744 and 22.157 ms. The two-depth p95/p99/maximum were 23.585/25.155/26.170 ms. All sixty local edits again uploaded one envelope and rebuilt zero roofs or primary castings. Peak process RSS reached 107,544 KiB on this run. [All clean-build samples](../../assets/history/n5/fullhd-clean-repeat.csv.gz)

In the two-depth run, CPU encode measured 2.163 / 3.732 / 4.045 / 4.744 ms (median/p95/p99/max). CPU fence submission measured .269 / .519 / 1.879 / 2.306 ms. Waiting for the fence measured 14.995 / 17.429 / 17.915 / 18.182 ms. Presentation-call return measured 1.078 / 1.652 / 1.810 / 2.072 ms. Fence wait includes queued device work and scheduling. No independent GPU timestamps or physical scanout times were available. Primary-only and two-depth workloads differ significantly. These static-editor results cannot establish a production gameplay frame rate.

Cold construction matters. The first enabled workshop update took 72.901 ms, including 31.703 ms of secondary framing. Its architectural map decode/pack took 107.250 ms and the complete profiled frame 255.033 ms. The two-depth cold update took 114.735 ms including 56.982 ms of secondary framing, with 180.841 ms for that frame after material residency. The first cold region settled in 209.7 ms on the initial capture and 515.3 ms when the clean-build creation recording ran alongside CPU verification. Warm region edits reused the primary assembly. [First interaction trace](../../assets/history/n5/workspace-edits-first.log) · [Clean-build recording trace](../../assets/history/n5/workspace-edits.log) The edit trace is an application measurement subject to event and capture scheduling.

| Peak GPU allocation estimates (bytes) | Workshop | Yard | Two depths |
| --- | ---: | ---: | ---: |
| Primary-only vertices | 1,944,000 | 1,328,880 | 5,136,480 |
| Vertices with architecture | 4,532,160 | 3,272,640 | 10,134,480 |

The sizes in this table are vertex-buffer bytes. Process high-water RSS in the first optimized run was 106,888 KiB. Resident packed texture allocations reached 75,900,120 bytes and Full HD color/stencil targets 16,588,800 bytes. The maximum reported render index was 196,608 bytes. These are resource-size estimates and a process-wide high-water mark across cases. Driver padding, total device residency and per-allocation CPU heap peaks were not measured. Cold generation and overdraw from genuinely overlapping depths remain significant on this adapter.

## 22–26. Review, platform status and next decisions

GCC 11.4 with `-Werror` built both Linux Debug and Release. The project-wide checks use clang-format 13 and clang-tidy 13 for first-party layout, naming and braces. The clean Release build compiled all 79 Ninja steps. Debug passed 13/13 CTest tests in 277.27 s and clean Release passed 13/13 in 127.91 s. The elapsed totals include the live JavaScript reference comparisons. The ASan/UBSan build ran the painter, architecture, editor, metric and organic invariant suites with leak detection enabled. The final fitting and opaque-format tests also passed their targeted sanitizer runs. The window checks caught stale object code after a document layout change during an incremental build. A clean Release rebuild and a complete creation/save/reopen/gallery pass verified the shipped layout. Header contracts cover metres, +Y down, immutable ownership, supported inputs and cache identities. Implementation comments identify tolerance decisions, roof validation, candidate rejection, depth projection, clipping and invalidation. Third-party code and immutable organic inputs retain their original contents. [Code-quality review](CODE-QUALITY-REVIEW.md)

Windows x64 remains pending. Check UTF-16 key parity, manifest paths, NTFS round-trips, fractional-DPI region editing, aperture transmission, GPU order and buffer retention on actual Windows hardware when authorized. The capture harness uses X11 and Linux-specific memory accounting. [Windows verification checklist](WINDOWS-VERIFICATION.md)

N5 implementation choices include an explicit **Region** tool with a hall default, preserving open structures until a region exists, a neutral canvas for comparison, a separate 900 × 560 reference-camera probe, an X11 gesture recorder, and one resident identity for each unchanged envelope. The planner uses conservative horizontal dependency groups so vertically separated rooms crossed by the same routes can share a recomputation. Tall connected levels, more depth planes, independent GPU timing and cold interaction remain priorities for measurement. Artistic acceptance of the architecture, walls, reveals and glass belongs to the user. Review the workshop, atrium, connected yard and two-depth views at gameplay scale and close range before choosing a material or performance follow-up.

### Reproduction from Native

```sh
cmake --preset linux -DCMAKE_CXX_FLAGS=-Werror
cmake --build --preset linux
ctest --preset linux --output-on-failure
cmake --preset linux-release -DCMAKE_CXX_FLAGS=-Werror
cmake --build --preset linux-release
ctest --preset linux-release --output-on-failure
cmake --build --preset linux-release --target check-format check-style
python3 tools/check-painter-assets.py
node tools/architecture-reference.cjs /tmp/n5-reference
build/linux-release/architecture_tests tests/fixtures/architecture.json
build/linux-release/architecture_probe gallery tests/fixtures/architecture.json /tmp/n5-gallery
build/linux-release/architecture_probe source tests/fixtures/architecture.json /tmp/n5-source
build/linux-release/architecture_probe bench tests/fixtures/architecture.json /tmp/n5-fullhd docs/n5/bearing-yard.foundry.json
python3 tools/architectureWindow.py /tmp/n5-workspace all --nested
```

Use the repository's pinned SDK and tools as described in the [build instructions](../../foundry/GUIDE.md). The two gallery commands, the benchmark and the window recorder require a working GPU/display. The window recorder additionally uses Pillow, xauth, Xwayland, X11 tools and the local xdotool binary. On an idle X11 desktop it can also run without the dedicated display option. Compare decoded RGB buffers before any lossy image export. The native stages are recorded in `6989316` (oracle), `c7ba7f4` (organizer), `d0cc9bf` (renderer), `6bfaca1` (editor), `ebbcc35` (measured improvements) and `3a86ff9` (overlapping-depth selection). Use the same documents, seed and camera when comparing historical output. Use fresh output directories when repeating measurements. For the sanitizer check configure a separate Debug tree with the same pinned SDK, add `-fsanitize=address,undefined -fno-omit-frame-pointer -Werror` to CMAKE_CXX_FLAGS, build the matching tests, and run CTest with `ASAN_OPTIONS=detect_leaks=1` and `UBSAN_OPTIONS=halt_on_error=1`. Leak detection requires a process environment that permits its thread inspection.

