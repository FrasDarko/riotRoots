# N3A verification · Interactive procedural editing

Foundry opens on an empty level. The recorded yard was authored in that window. Its four surfaces include a sloped gallery and a second, independently supported structure. Saving writes metric authoring data. Reopening in another Foundry process reconstructs the castings using the shared 4.2 generator.

[Open the recorded level](../../assets/levels/recorded/gantry-yard.foundry.json) · [Watch the window recording](../../assets/history/images/n3a-editing.gif) · [Build and controls](../../foundry/GUIDE.md)

## Working session

1. Start Foundry and press **N**. Use **P** to click the control vertices from left to right. **Enter** commits each surface. The first three decks show the planner's missing-bearing diagnostic.
2. Use **A** to place physical mounts below the surfaces. Generation commits the bearings and fills the organic silhouettes. Use **V** to drag the right endpoint of the sloped gallery. The control polygon previews the change until release.
3. Draw a separate deck on the right and give it its own mount. Drag the first deck by its line. The trace reports one generated island and one reused island. The right structure also matches pixel for pixel before and after the translation with selection cleared in that region. Select the first deck and press **W** to inspect its real bearing ID and number of deck contacts.
4. Drag a protected rectangle with **R**. Undo the reservation and the preceding move with **Z** twice. Redo both with **Y** twice. Enter seed 144 with **S**. Each local edit reuses the right island. The level seed change regenerates both islands.
5. Save with **F2**, close the process and open the file again. All four decks rebuild. The same canvas was recovered after panning, zooming, resizing to 800 × 540 and restoring the fitted view. **O** was also exercised from a new empty document in the running process. **F1** lists the controls, **Home** fits the level, and middle drag, arrows and the wheel navigate. **Delete** removes a selected deck. Unavailable undo/redo and invalid edits report the reason in the footer.

| Before adding mounts | Local edit and bearing inspection |
|---|---|
| ![Three authored surfaces marked as missing an eligible mounting point](../../assets/history/images/n3a-unresolved.png) | ![Three levels of construction on the left and a separate mounted deck on the right](../../assets/history/images/n3a-inspection.png) |

![Reopened yard with four built decks, three authored mounts and a rectangular reservation](../../assets/history/images/n3a-reopened.png)

## File contract and compatibility

| Data | Native behavior |
|---|---|
| File and generator versions | Accept v3, meters, structure 4.2, uint32 global seed, and string space/asset version tags. Preserve the architecture version, including its historical absence. Explicitly reject v1 pixel files, v2, unknown document versions, other structure generators and other units. There is no implicit conversion. |
| Paths | Stable UTF-16 owner keys, serialized as UTF-8 JSON. X increases by at least 0.025 m. Coordinates are finite with magnitude below 1,000,000 m. A path has at least two control vertices. Structurally out-of-range paths remain visible drafts. Interpret front/back depth, rounding up to 6 m, per-path seed, local variant and required bearing. |
| Supports | Interpret explicit mount and foundation anchors, transformed external-module sockets and confirmed horizontal foundation beds. The bearing lattice uses the reference 2.5 m edge clearance and nominal 8 m spacing. Explicit owner IDs take precedence across the whole site. Profiles wider than 100 m claim no bed stations. A reference ground elevation supplies no support. Exceptional anchors and external-module resources are preserved. |
| Reservations | Interpret explicit GameplayClearance and MechanismReservedSpace boxes. Gameplay reservations affect both depth planes, background layers affect rear construction, and foreground reservations stay outside structural generation. The editor creates gameplay boxes. Other reservation kinds are retained. |
| Deferred data | Preserve architectural settings and corrections, unresolved override owners, lighting, jump settings, area marks, infill, surveyed solids and unknown fields. The Why? panel pages through retained field groups. Area-derived reservations, facade grouping and propagation of support through surveyed solids are outside current coverage. Files relying on those features can produce a different partial preview. |
| Save contract | Keep original extension fields on the corresponding stable record and preserve inactive records. Preserve subfields on a moved vertex by vertex index. Keep authored traversal order and persist the native allocation cursor `nextObjectId`. New native files contain authored inputs only. Camera, selected owner, history, castings, graph and contour caches belong outside persistence. |
| Errors and limits | Reject malformed JSON, ambiguous duplicate properties, duplicate authored owner IDs, invalid metric input and invalid supported settings before publication. Source documents must use valid Unicode. Round trips preserve supported numeric values and JSON data, while whitespace, object-key ordering and lexical number spellings may change. Opaque extensions have no native semantic validator. |

The implementation uses nlohmann/json 3.10.5, MIT/Expat, Ubuntu package `3.10.5-2`. Its DOM allows unknown nested fields to survive edits. Its parser callback detects duplicate keys, and its number types cover the generator's uint32 seeds and binary64 coordinates. The header-only dependency is private to the core implementation and validation tests. The bootstrap extracts the pinned package locally. [Package lock](../../tools/legacy/jammy-packages.lock)

## History, locality and reconstruction

The controller keeps a draft for an active drag. Releasing the pointer publishes one authored transaction. Undo/redo stores authored snapshots and revision numbers. All snapshots from an imported level share its immutable source. An invalid edit leaves the published document, geometry and history intact. Saving writes a unique temporary sibling, closes it and renames it onto the destination.

On a committed edit the shared cache rebuilds the dependency descriptions. It expands each path's X interval by 8 m and merges touching intervals per depth plane. It restores authored path order inside each component, includes reachable bearings within 5 m of a deck, and includes reservations intersecting that component's influence interval. It incorporates the seed, sorted local overrides, rounded profiles and required bearing IDs. A failed required-bearing test removes the affected path and retries the remaining assembly to closure. Components with identical dependency descriptions retain the same immutable structure object. [Shared implementation](../../riotEngine/level/src/constructionIslands.cpp)

| Action | Observed result |
|---|---|
| Edit one of two independent structures | The unaffected result retains its actual object identity, including IDs, castings, graph, contours and decisions. |
| Connect the two with a third path, then delete that path | Two components merge into one. Removing the connecting path builds two components again. The distant result equals its complete pre-merge value. |
| Modify a shared bearing or reservation | A mount shared by front and rear invalidates both. A background reservation affects the rear alone. A single gameplay reservation spanning two horizontal components invalidates both. |
| Explicit owner collides with a derived station ID | The authored owner has priority even outside the island. A separate overlong draft cannot exhaust the valid deck’s bed-station budget. |
| Undo, redo, delete, branch, save, reopen | Undo restores the prior metric document and procedural result. Opening clears history. Returning to the saved revision clears the dirty indicator. Independent reconstruction compares ordered vertices, guide points, outlines, holes, graph nodes and edges, contours, IDs and decisions. |
| Pan, zoom, fit, resize | Display operations transform cached world data. They do not enter the document transaction or island generation path. |

The ten archived 4.6.1 levels and the recorded yard each passed native serialize/parse and complete reconstruction checks. Two byte-for-byte source fixtures (platform and workshop) are committed for standalone tests. The live integrated oracle also compares every generated island against the locked legacy adapter on the platform, workshop, recorded yard, rounded local reroll and rear-plane inputs. Original fixture identities and serialized generator tags retain their required spelling. [Native tests](../../foundry/tests/levelEditorTests.cpp) · [Integrated oracle](../../tools/legacy/organic-parity.mjs)

The [saved view](../../assets/history/images/n3a-saved.png) and the [reopened view](../../assets/history/images/n3a-reopened.png) use the same fitted camera. Their 960 × 532 RGB world-canvas regions, excluding the toolbar and file feedback, have the same SHA-256, `471b27cb1785d8a88d1fbfd8ad29092c6a1b2fe00d6b551510452b62f62a07fe`.

## Interactive measurements

The Release trace measures 15 actual edit commits in the recording on the Intel Core i5-5200U, HD Graphics 5500, Mesa Vulkan, SDL 3.4.2 and a 960 × 600 X11 window. Timing begins on the finishing input event. Document time covers preparing the authored revision. Dependency time includes validation, grouping, lookup and publication of the island map. Generation time excludes contour union. Visualization covers drawing and SDL frame submission. Total also includes event dispatch, history publication and loop overhead. All clocks are monotonic. Measurements end at presentation submission and exclude physical scanout, file I/O and the time the user spends drawing.

| Stage | Median ms | Maximum ms |
|---|---:|---:|
| Document modification | 0.010 | 0.030 |
| Dependency analysis | 0.024 | 0.032 |
| Procedural generation excluding union | 0.574 | 0.783 |
| Contour union | 4.890 | 6.472 |
| Visualization and frame submission | 0.658 | 1.508 |
| Committed interaction to submitted frame | 6.276 | 9.090 |

With 15 samples the nearest-rank p95 equals the maximum. Each row is an independent distribution. Contour union dominates the slower edits. The measured yard supports synchronous generation on gesture completion and a lightweight preview during motion. Large connected levels still need their own latency measurements. [Timing of each recorded edit](../../assets/history/measurements/n3a-edit-latency.csv)

## Linux regression and quality gates

GCC 11.4 builds the Debug and Release targets with C++20, Ninja and first-party warnings as errors. The shared generator retains disabled floating-point contraction. CTest includes the metric vectors and camera, native structural invariants, live sections, planner, full hashes, extended oracle replay, authored session tests and the integrated level oracle. The original manifest is the check for all 27 case/seed fingerprints. The extended stage replays 127 native requests. Clang-format 13 checks the entire first-party C++ tree. Clang-tidy 13 enforces the project naming and braces rules. The added interfaces were also parsed with Clang documentation warnings promoted to errors. [Review](CODE-QUALITY-REVIEW.md)

| Check | Outcome |
|---|---|
| Debug / Release | 11/11 CTest entries in each configuration with the live reference enabled. All 27 complete SHA-256 fingerprints match the approved manifest. |
| Warnings and layout | First-party targets built with `-Wall -Wextra -Wpedantic -Wshadow -Werror`. Project-wide clang-format and naming/braces analysis passed. |
| ASan and UBSan | Five instrumented Debug test groups passed, including authored transactions, metric and native structural invariants, all 27 full fingerprints and the integrated level oracle. A software-rendered capture of the opened yard also completed. |
| LeakSanitizer | The sandbox ptrace restriction prevented a leak scan. The opened-yard capture then completed outside that restriction with leak detection enabled and no findings. |
| Source integrity | Both archived fixtures compare byte for byte with their locked Git objects. The protected manifest SHA-256 is `5774720b9d8142f1a5c177c2d26efab386ff513df487eb5c69e1e654b797d0e7`. The reference checkout has no tracked modifications. |

## Verification commands

```sh
cmake --preset linux -DCMAKE_CXX_FLAGS=-Werror -DRIOT_REFERENCE_NODE=/absolute/path/to/node
cmake --build --preset linux
ctest --preset linux
cmake --build --preset linux --target check-format check-style
cmake --preset linux-release -DCMAKE_CXX_FLAGS=-Werror -DRIOT_REFERENCE_NODE=/absolute/path/to/node
cmake --build --preset linux-release
ctest --preset linux-release
./build/linux-release/level_tests tests/fixtures/levels build/linux-release/reopen.json \
    docs/examples/gantry-yard.foundry.json ../Kovnica/prikazi/faza-4-6-1/*.foundry.json
./build/linux-release/foundry --trace --open docs/examples/gantry-yard.foundry.json
```

## Limits and recommended N3B rendering work

N3A supports creation of anchors and reservations, with undo/redo for both. Individual anchor and reservation manipulation, arbitrary profile reordering in the UI, full legacy migration and production inspector widgets remain future work. Importing a currently unsupported version requires a separately reviewed migration. Authored history grows with the editing session. Windows x64 packaging, Unicode file handling, DPI, atomic replacement and generator parity await explicit Windows verification. [Windows checklist](WINDOWS-VERIFICATION.md)

For N3B, begin with one existing approved casting, its stable owner, its actual contour including holes, and its metric guide. Derive disposable render data keyed by the island result and material version. Keep pivots, physical extent, UV coordinates and material maps in shared data usable by Foundry and the runtime. Prototype one registered material pass on SDL GPU. Compare the unlit mask, registered albedo, normals, relief and lit result at fixed world coordinates under several zoom levels. Keep authoring overlays in a separate final editor pass. The protected structural fingerprints remain the geometry gate. Material and architectural appearance require separate artistic review. [Rendering roadmap](MIGRATION.md)
