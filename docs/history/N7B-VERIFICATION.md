# N7B · Advanced natural geological formations

## Working baseline and visual evidence

The starting revision was the native N6.1 release at `56ad158`. N7A's metric terrain documents, five interpretations and historical captures provided the geometry control. Its section builder emitted a roof, an optional ligament and a basal bed around each opening. Its land planner seated each elevated shelf on one receiving route whose horizontal span overlapped the shelf. Those two decisions account for the closed bridge silhouette and the repeated shallow lower contour visible in the original images. [N7A comparison](../../assets/history/n7a/GALLERY.md) · [N6.1 verification](N6.1-VERIFICATION.md)

Review covered all seven reference boards, the written specification and acceptance tests, the JSON/SVG/PNG walking example and the existing N7A comparison and detail images. The 15 entries in the existing reference checksum manifest matched. N01 informed the wide asymmetric soffit and solid-to-open transitions. N02 guided comparison of rock-to-void ratios, N03 the grounded branches, and N04 the independent shelves and gaps. H01 supplies the scale and future walking-depth direction. R02 and R08 informed junction asymmetry. [Reference interpretation](NATURAL-TERRAIN.md)

The gallery contains actual SDL/Vulkan Foundry captures from the Intel HD Graphics 5500, with neutral rock values, orthographic projection and a 1.75 m ruler. The four controlled views use identical authored input, style, seed, camera and drawable size. The independent baseline check compares every pixel above the 30-pixel caption against the archived N7A Natural Bridges screenshot at the original camera. The compared pixels were identical. All 22 geometry captures were rendered again after optimizing support selection and remained byte-identical. [A–D comparison](../../assets/history/n7b/comparison.png) · [Full gallery, five interpretations and close views](../../assets/history/n7b/GALLERY.md) · [Backend and camera log](../../assets/history/n7b/capture.log)

A separate run exercised the live inspection window with mouse and keyboard input. Selecting Branched changed canvas pixels. F1 opened the actual bearing graph. Choosing the first study and returning to the last restored the same D geometry on the same camera. [Study selector](../../assets/history/n7b/images/study-selector.png) · [Native Why? panel](../../assets/history/n7b/images/inspector.png) · [Window reproduction](../../tools/legacy/terrainWindow.py)

## Main land, cavities and open spans

| Study | Geometric rule |
|---|---|
| A · N7A | Reproduce the original body grammar and support planning. The public default remains A for existing callers. |
| B · Double depth | Multiply the original depth of main land by two before clipping to reservations and lower walking lines. The shelf body and support strips match A. This isolates the effect of extra mass and leaves its closed basal strip visible. |
| C · Deep land | Relate depth in metres to bank width, local relief sampled over six metres and slowly varying strata. Use the deep-section grammar for cliffs, channels and chambers. Preserve the original elevated shelf and bearing policy. |
| D · Adaptive | Combine width, local topographic relief, edge distance and long-wavelength erosion. Exposed cliff faces can be undercut, narrow headlands can stay solid, and broad continuous lines can form bridges. The adaptive bearing planner can attach offset shelves, reuse a trunk or add an independent second bearing. |

For C the uncut ground depth starts at 8.5 m, increases by 0.35 m per metre of bank width up to a 13 m contribution, and increases with local relief and a seeded low-frequency component. D also varies the depth near an exposed cliff and allows a side opening under its lip. Each column is bounded beneath its own authored line. There is no common foundation plane. The centre of a deep basin can lie outside a gameplay-scale view. Deep strata increase the height of a strip without adding rows of underground vertices. [Section mathematics](../../riotEngine/procgen/legacyTerrain/src/geometry.cpp)

A **natural bridge** has a continuous authored top. A single variable-depth interval forms its deck, deepens into the two abutments, and leaves the centre open to the space below. The 33 m authored crossing bears on two separate banks with a protected 12 m wide ravine beneath it. The western contact is at approximately **(−9.72, 5.84) m** and the eastern at **(12.06, 5.98) m**. Without the authored crossing those banks have no intervening walkable line. [Crossing diagnostics](../../assets/history/n7b/images/rift-crossing.png) · [Grounded contacts](../../assets/history/n7b/rift-contacts.txt)

A **cavern** retains a floor. Its roof and floor use different erosion profiles and openings can be asymmetric. A **recess** retains a visible backing layer. A **geological arch** is an internal curved ligament with two springings and a raised, offset crown inside a deeper host. It can have air both above and beneath the ligament, while the separately rooted chamber floor remains. A **cliff overhang** forms when erosion reaches the exposed side. An **elevated cantilever** can instead reach a trunk on one side, with a free outer lip. Each has different occupied sections or support contacts. [Cavern](../../assets/history/n7b/images/cavern.png) · [Recess](../../assets/history/n7b/images/recess.png) · [Internal arch](../../assets/history/n7b/images/geological-arch.png) · [One-sided shelf](../../assets/history/n7b/images/cantilever.png)

## Bearing graph, local junctions and cache ownership

A declared or inferred land bank owns its geological root. For D, the existing sparse span sweep considers potential receivers separated by less than six horizontal metres. Auto classification still requires actual overlapping authored spans. The planner considers only previously grounded receivers, checks vertical separation and limits lateral reach relative to rise. It ranks candidate feet by displacement, height and position relative to the desired crown. A shelf at least 7 m wide can receive a second bearing with a crown separated from the first by at least 44% of shelf width. Those dimensions are study parameters.

A junction candidate samples an actual quad in the receiver's previously seated primary support. Its new arm terminates inside that mesh and reuses the trunk to ground. Intermediate rows share their edge vertices and the sweep changes width and bends between the receiving slopes. The arm's two witnesses must lie inside its generated material. The upper witness must also lie in the completed shelf. The lower witness must lie in the completed receiving body or trunk, and the receiver must itself remain grounded. Checks run in seating order. If the preferred bearing fails its final check, a valid independent second foot can still carry the shelf. Nearby reservations and other walking profiles constrain the swept mesh. [Bearing selection and incidence checks](../../riotEngine/procgen/legacyTerrain/src/bearings.cpp) · [Publication and invalidation](../../riotEngine/procgen/legacyTerrain/src/land.cpp)

The offset fixture has six grounded routes. Its western cantilever enters the main shoulder's trunk, and its high shelf reaches another elevated support. The rift fixture retains the unresolved remote route with an explicit reach explanation. A deliberately blocked test shelf reports the reservation that blocked a trial. Why? shows the direct receiver, grounded root and world-space contact, including additional feet. No incidental rock edge enters the neutral collision list. [Shared-junction diagnostics](../../assets/history/n7b/images/needles.png) · [Measured contact graph](../../assets/history/n7b/needles-contacts.txt)

| Responsibility | Reused or extended implementation |
|---|---|
| Metric input | The v1 terrain document, stable owner IDs, resolution checks, seeds, bounds and exact neutral surfaces are unchanged. No study fields are written into authored documents. |
| Geological operations | The existing section and buttress builders gained local erosion and contact shapes. Openings remain bounded vertical intervals. The localized inclined supports are independent quad sweeps. Joining by verified material overlap avoids global polygon union and duplicate trunk storage. |
| Grounded policy | `Land` maintains horizontal components, immutable body/primary/secondary meshes and their exact signatures. `bearings.cpp` handles real candidate selection and incidence. The geometry builders do not know whether a receiver is ground, a shelf or a trunk. |
| Local regeneration | Bodies retain 8 m section keys and a 6 m profile halo. The owner extent participates in the deep bay layout. A height edit stages the affected horizontal component, recomputes support decisions, and republishes only changed mesh data. A successful bearing choice retains the ordered candidate owners and currently available trunks, root identities, local profile samples, relevant obstacle bounds, seed and interpretation. An unchanged context can reuse the ranking. A weak mesh identity detects a changed receiving trunk without retaining retired geometry. Rejected or promoted final contacts are reranked. Changing world study, seed or horizontal extent can change more sections. |
| Authoring and presentation | The same native SDL compositor, ImGui option help, orthographic camera, seed entry, neutral projection and reusable vertex buffer draw the studies. Fitting a view reads published geometry. Mesh generation receives no drawable dimensions. |

## Regression and performance evidence

The original N7A ground tests remain enabled. The new topology test covers all five styles, exact vertices and neutral collision, positive contact incidence, section-edge material intervals, document reordering, independent mesh identity and local edits against full reconstruction. The ten original fixture owners all resolve over 64 seeds × five adaptive interpretations (**3,200 grounded route instances**). B and C retain the exact elevated body and support strips of A. Separate assertions cover a no-floor bridge, a cavern floor, two independent roots, two shared trunk junctions, a protected ravine, a blocked bearing and a folded walk. [Topology tests](../../riotEngine/tests/terrainTests.cpp)

Both complete Linux suites passed **19/19** (Debug 229.49 s, Release 236.14 s), including the 27 approved industrial fingerprints, 60 locked architectural cases, N6.1 spatial/editor regressions and original N7A checks. The terrain suites were also rerun after widening the geological bay index to 64 bits. An isolated section test exercises an index beyond the signed 32-bit range without allocating all intervening sections. The cache regression also compares a connected bank to fresh reconstruction after a local height change and after adding a reservation that invalidates an earlier foot. Both configurations build with warnings as errors. The first-party formatting target and configured clang-tidy naming/braces checks passed. AddressSanitizer, LeakSanitizer and UBSan passed both terrain tests on the final build (14.07 s). Leak checking used a Linux execution context with thread inspection available.

The controlled CPU measurements used the release executable (`-O3 -DNDEBUG`, GCC 11.4, Intel Core i5-5200U). The six N7A workloads were repeated with the same documents, edits and camera settings for A and D. Two additional workloads exercise an authored long crossing and repeated shared junctions. Each raw file contains **101 cold constructions and 101 single-height edits**. The same owner, vertex and displacement are used in both studies. The probe times projection into a reusable SDL vertex vector, without presenting frames to a GPU. Counts of resident material vertices refer to stored quad corners, and triangle counts exclude collapsed triangles and through-space diagnostics.

Times below are milliseconds. The A columns show the baseline median. D columns give **median / p95 / p99 / maximum** over 101 samples of that operation.

| Workload | A cold | D cold | A edit | D edit |
|---|---:|---:|---:|---:|
| Original ten routes | 0.995 | 0.784 / 1.057 / 1.261 / 1.302 | 0.339 | 0.384 / 0.563 / 0.752 / 0.754 |
| 1.28 km bank | 11.669 | 5.791 / 7.123 / 8.900 / 9.186 | 0.638 | 0.496 / 0.768 / 0.843 / 1.125 |
| 50 elevated shelves | 7.046 | 5.247 / 7.035 / 7.779 / 12.781 | 1.092 | 1.187 / 2.429 / 2.921 / 5.165 |
| 150 connected shelves | 14.005 | 23.221 / 28.669 / 30.188 / 31.757 | 2.994 | 5.408 / 7.993 / 8.813 / 9.874 |
| 60 separated banks | 10.356 | 4.408 / 6.435 / 7.322 / 7.332 | 0.257 | 0.102 / 0.181 / 0.220 / 0.269 |
| 60 sparse banks | 9.446 | 5.706 / 7.342 / 7.767 / 7.818 | 0.241 | 0.128 / 0.239 / 0.420 / 0.599 |
| Long crossing and deep ravine | 1.056 | 0.851 / 1.372 / 1.580 / 1.646 | 0.393 | 0.350 / 0.612 / 0.955 / 1.453 |
| Shared offset shelves | 0.718 | 0.685 / 0.991 / 1.278 / 1.357 | 0.559 | 0.527 / 0.715 / 0.961 / 1.845 |

| Adaptive workload | Retained mesh KiB | Peak process KiB | Material corners / triangles | Sections rebuilt / reused per edit | Cached bearing choices per edit |
|---|---:|---:|---:|---:|---:|
| Original ten routes | 242.0 | 5,120 | 7,836 / 3,912 | 4 / 14 | 4 |
| 1.28 km bank | 3,859.1 | 8,960 | 84,488 / 42,158 | 3 / 157 | 0 |
| 50 elevated shelves | 1,614.4 | 7,272 | 55,060 / 27,514 | 4 / 98 | 44 |
| 150 connected shelves | 2,289.3 | 8,704 | 92,064 / 46,016 | 8 / 234 | 132 |
| 60 separated banks | 2,659.9 | 7,424 | 62,292 / 31,026 | 2 / 0 | 0 |
| 60 sparse banks | 2,674.5 | 7,424 | 62,272 / 31,016 | 2 / 0 | 0 |
| Long crossing and deep ravine | 318.9 | 5,248 | 11,124 / 5,558 | 4 / 13 | 1 |
| Shared offset shelves | 155.0 | 4,992 | 5,344 / 2,670 | 7 / 6 | 0 |

The first adaptive planner took **13.208 ms** per median edit on the 150-shelf bank. After caching exact candidate-selection inputs it took **5.408 ms**, a **59% reduction**. The median edit reused 149 supports and 132 bearing decisions. Candidate contexts cost memory and cold preparation. Final grounding still checks the published contacts. [Initial adaptive trace](../../assets/history/n7b/optimization/before-connected.csv.gz) · [Final adaptive trace](../../assets/history/n7b/measurements/adaptive-connected.csv.gz)

On the original ten routes D took **0.784 ms cold** and **0.384 ms for a local edit**. A in the same run took **0.995 / 0.339 ms**. The historical N6.1 reference was **1.028 / 0.337 ms**. On the 1.28 km bank, D rebuilt 3 sections and reused 157 at the median. For the sparse and independent scenes, local cache counts refer only to the affected component; untouched components are never staged. The 150-shelf case remains the most expensive cold workload: each eligible receiver and potential shared trunk must be evaluated before a ranking can be reused.

Across all 3,232 timed constructions and edits, pre- and post-cache traces matched on section and support counts, strip capacity, generated corners and triangles, and projected vertex count. The two topology suites separately check actual point incidence and exact reconstruction. The connected-case process peaked at 8,704 KiB after the optimization and 8,040 KiB in the initial pass. [Verification record](../../assets/history/n7b/checks.txt)

The distributions file contains median, p95, p99 and maximum for validation, planning, support, cross-section construction, body mesh emission, completed-joint validation, local regeneration, CPU projection, generated counts and cache traffic. `support_ms` includes constructing candidate support geometry. `junction_ms` measures the final material/grounding pass. Buffer capacity measures retained meshes and their allocated strips. Process peak RSS also includes signatures, temporaries, code and the projection buffer. These measurements describe the geometry inspector. [Distributions](../../assets/history/n7b/distributions.csv) · [Raw samples and peak RSS](../../assets/history/n7b/measurements) · [Benchmark entry point](../../foundry/tests/probes/terrainProbe.cpp)

## Boundaries and decisions for evaluation

- The 6 m neighbour search, maximum of two bearings per shelf, deep-bed coefficients, station spacing and morphology thresholds are engineering choices for the study. The UI keeps all four trials available. None has artistic approval.
- A grounded bank ends at a finite geological cut. A complete overview can show that lower boundary. Gameplay-scale crops show how the same mass reads close up. Bank shape depends on authored width, local topography and seed.
- Monotone sections express cliff walls, side undercuts, chambers and curved ligaments. Local support sweeps handle oblique contacts and shared junctions. Vertical or folded authored walks retain their coordinates with an explicit diagnostic. Automatic arbitrary cave networks and global contour fusion remain unimplemented.
- Growth of the graph is bounded. A trunk junction targets a prior primary support. Secondary members can carry their shelf, but do not become arbitrary attachment targets for new junctions. Conservative obstruction tests can reject a geometric near miss.
- The collision description contains exact authored walking lines and their grounded state. Passage clearance is an authored reservation or geometric observation. Character traversal, production materials and final gameplay performance require their own acceptance.
- Windows x64 and Wine remain pending explicit authorization. N7C is recommended for the walking surface's foreground edge and rear contact depth, following evaluation of these silhouettes. [Platform checklist](WINDOWS-VERIFICATION.md)

## Reproduction on Linux

From the native checkout, use the configured Linux trees and the adjacent read-only JavaScript reference for the existing industrial and spatial regressions.

```sh
cmake --build build/linux-debug -j2
ctest --test-dir build/linux-debug --output-on-failure
cmake --build build/linux-release -j2
ctest --test-dir build/linux-release --output-on-failure
cmake --build build/linux-release --target check-format
python3 tools/verifyTerrain.py fixture
python3 tools/verifyTerrain.py geology-gallery
python3 tools/terrainWindow.py docs/n7b/images --nested
python3 tools/verifyTerrain.py geology-benchmark
./build/linux-release/terrain_probe --contacts assets/terrain/needles.json
./build/linux-release/foundry --terrain --variation adaptive --formation bridges
```
