# N6 · Advanced native authoring

## 1. Starting point and source review

Native N5 at `d227c9a` already had metric v3 paths, mount and reservation moves, editable spatial regions, whole-document transactions, per-component seeds, required bearing checks, legacy role corrections and exact roof-input reuse. Selection could cycle overlapping regions. The organizer already recorded support failures, space conflicts and aperture selection. The historic field key in the 4.6.1 implementation combines a room and section with both bounding axes. The native code retains that spelling, including its UTF-16 IDs. The historical interactive assembly adapter rejects a pinned path when the recorded anchor list omits its required ID. The native inspector exposes that same recorded support decision. [Legacy assembly adapter](../../../Kovnica/eksperiment/interaktivno/cjeline.js) · [Legacy editor](../../../Kovnica/eksperiment/interaktivno/editor.js) The original organic 4.2 generator and its fixtures remain the acceptance reference. [N3A](N3A-VERIFICATION.md) · [N4](N4-VERIFICATION.md) · [N5 source inventory](N5-VERIFICATION.md) · [Migration roadmap](MIGRATION.md)

## 2. Advanced editing

Foundry now accepts a tread drawn in either horizontal direction and normalizes the completed polyline to increasing X. Height can rise or fall at every click. The inspector exposes route curvature, depth plane, physical bearing and local variant. Select a vertex to insert a midpoint on the adjacent segment or remove the vertex. Select a reservation to change its affected plane. Ctrl+click groups authored routes, mounts, reservations and rooms for a single translation. Generated fields have their own context. [Editor transactions](../../foundry/editing/editSession.cpp) · [Owner inspector](../../foundry/editor/inspector.cpp)

## 3. Local correction semantics

| Action | Authored exception | Effective scope |
| --- | --- | --- |
| Auto | No field exception | The room function and the scored, eligible treatments choose the result. |
| Regenerate structure | Existing per-route `elementOverrides.variant` | Seeds the connected structural assembly and the architectural site that consumes it. |
| Regenerate opening | Optional unsigned `variation` | Selects the opening's deterministic recess and the skew where its profile supports skew. |
| Override | Existing `organicFields[field]` | Requests an eligible solid wall, window, niche, portal or open side. |
| Lock current role | `nativeFieldChoicesV1[field].lock` | Records the currently resolved treatment under the exact generated field identity. |
| Suppress opening | `suppressOpening` | Omits an optional aperture and generates the supported wall. |
| Reset to Auto | Erases the role and native choice for that field | Re-evaluates the generator with the current seed. Bearing and structural variant have separate Auto controls. |

Identical inputs reconstruct the same result. The level stores metric intent and exceptions. Generated panels, meshes and textures remain disposable.

## 4. Locks and suppression

A window role lock survives a global seed change if its bay and eligibility survive. Dimensions follow the actual geometry, and an opening's independent variation can also be saved. A structural variant still combines with the global seed. Suppression is available on optional openings away from crossing thresholds. A covered passage keeps its open sides. Roofs, primary columns and mandatory attachments have no suppression control. [Infill selection](../../riotEngine/procgen/architecture/src/infill.cpp) · [Lock evidence](../../assets/history/n6/locked-field.webp) · [Suppressed aperture](../../assets/history/n6/suppressed-opening.webp)

## 5. Identity and persistence

The section ordinal and both axis IDs belong to the key. An edit that changes the effective topology can remove that key, even when the bay looks similar on screen. The saved exception stays on its original key. Import reserves missing room, axis and bearing IDs referenced by corrections, including files with no allocation cursor. Foreign structural override tables and per-route records survive unrelated edits and disable incompatible rerolls. Undo, a split or a compatible seed can bring it back. The region's independent stable ID survives a move or resize. A bridge test merges two primary assemblies, then removes the bridge and recovers the original applicable correction. The tests also cover unrelated edits, resize, group movement, seed changes, removed owners and reopening. Explicit vertex insertion and removal retain extension data on surviving source vertices. Unsupported extensions and historical generator tags keep their serialized representation. [Persistence tests](../../foundry/tests/levelEditorTests.cpp) · [Saved level](../../assets/levels/advanced-yard/foundry-yard.foundry.json)

## 6. Conflicts

The organizer records eligible treatments before ranking them. Open covered sides, a protected route crossing and insufficient opening clearance reject incompatible treatments. An absent field and an authored request that its field can no longer satisfy remain inspectable. A failed construction still has its independent structural rejection. In the recording, seed 38 retains the locked window, while seed 431 changes its bounding column. Undo restores the same field. Changing the hall to a passage separately invalidates the requested glass. Deleting the owner preserves the saved key. [Changed axis](../../assets/history/n6/changed-axis.webp) · [Passage document](../../assets/levels/advanced-yard/conflict.foundry.json) · [Removed owner](../../assets/levels/advanced-yard/absent.foundry.json)

## 7. Editor workflow

Draw gameplay routes, place real bearings, then mark the functional spaces. A region's **Why? → Inspect bay** offers generated fields from actual planning decisions. Picking on the canvas accounts for the field's depth projection. The contextual panel explains the role, eligible alternatives, roots and local state. Select blank canvas to inspect saved corrections including missing owners. **Last committed edit** lists rebuilt or removed structural and architectural component keys. Shift+click continues to cycle overlapping regions. A drag commits on release and a group translation has one undo step. [Group selection](../../assets/history/n6/move-group.webp) · [Region and field controls](../../foundry/editor/regionInspector.cpp)

## 8. Native demonstration

The recording starts in an empty editor. Two landings and a connecting deck share verified physical receivers. A separate hall carries a lower and upper gallery and an enclosed workshop mounted on the hall's columns. The session inserts and removes a route vertex, then uses local structural regeneration, field override, opening variation, lock, incompatible and compatible seed changes, suppression, Auto, grouped movement, owner removal, Undo/Redo and Save As followed by reopening. The reconstruction test checks both entrance endpoints, the mounted partition, occupied gallery routes and the exact selected field across five saved documents. F12 only reports visible control positions to the verification driver. All mutations go through the native window. [Actual recording](../../assets/history/n6/editing.webp) · [Whole yard](../../assets/history/n6/yard.webp) · [Hall and workshop](../../assets/history/n6/gallery-hall.webp) · [Reopened level](../../assets/history/n6/reopened.webp) · [Reopen trace](../../assets/history/n6/reopen.log) · [Reconstruction test](../../riotEngine/tests/advancedAuthoring.cpp)

## 9. Rendering bottlenecks

The same Intel HD Graphics 5500, Mesa 23.2.1 and SDL 3.4.2 Vulkan path ran both revisions. Full HD material-fence waits dominate the moving two-depth workload. After optimization the median encode, fence submission, wait and presentation-call return were 2.263, 0.291, 16.679 and 1.224 ms. Fence time includes queued device work and scheduling. Driver memory bandwidth, pure shader execution and physical scanout were not independently instrumented.

The shared painter preserves ordered stencil masks, openings, translucent glass and multiple opaque surfaces within each building. The offline coverage probe samples actual projected facade triangles and their entrance stencils on an eight-pixel grid. It counts geometric overlap before later structural castings and samples transmission geometry without evaluating its alpha. Of 32,400 sampled positions in the two-depth case, 10,156 met facade material triangles and 6,030 of those met multiple facades. The tally was 18,076 shaded triangle hits, including 7,585 glass hits, versus 4,244 total hits in the connected passage case. Whole-envelope occlusion would hide valid geometry behind those openings. Per-material reordering across translucent surfaces would change composition. [Coverage measurement](../../assets/history/n6/coverage.csv) · [Probe](../../foundry/tests/probes/architectureProbe.cpp)

## 10. Implemented optimizations

Albedo-only architectural registrations previously allocated, filled, uploaded and mipmapped two additional full-sized constant images. They now use two exact single-texel linear textures. Materials with constant height skip four neighbour fetches. Every registered source map retains its native resolution and filtering. The existing bounded mesh cache and single asynchronous material loader continue to publish immutable catalog entries independently of the current scene. A selection or drag overlay can composite the previous transparent color target without another material pass. Camera, revision, target extent, appearance and published-map changes invalidate it. A frame with zero visible geometry never composites an old scene. The editing canvas still composites the cached material target and redraws its grid and guides when their overlay changes. In the production editing window, a selection overlay repainted in 0.597 ms with zero material draws. The software silhouette fallback has no GPU material target. [Overlay trace](../../assets/history/n6/overlay.log)

The first workshop's incremental architectural decode/packing took 148.052 ms before and 94.905 ms after. Upload submission including mesh preparation transfers took 73.841 and 41.124 ms. Cold roof generation in that case took 31.049 and 30.626 ms. The two-depth roof took 45.868 and 52.259 ms. These are single cold observations. Architecture appears on demand. Identical roof requests reuse the existing secondary frame. In the final recording the first region responded in 36.222 ms and reached full paint in 369.655 ms. On the same gesture in an earlier N6 capture, the first region appeared in 9.343 ms and reached full paint in 130.456 ms. A recording alongside clean compilation measured 268.623 and 381.226 ms respectively, with a subsequent region gesture reaching 1,672.774 ms. These single observations include host scheduling, rendering and recording. They show why the synchronous first frame and final material residency are tracked separately. [First region](../../assets/history/n6/first-region.log) · [Concurrent-build capture](../../assets/history/n6/region-under-load.log) · [Native interaction trace](../../assets/history/n6/editing.log)

## 11. Controlled before and after

Identical documents, materials, cameras, light, drawables and timing boundaries were used for 726 N5 frames per revision and 360 N4 window frames per revision. The N5 warm population contains 120 frames per case per enabled state, including 20 field edits. The N4 warm population contains 359 continuously presented frames. The median averages the middle two, and the upper percentiles use nearest rank. All paired N5 rows have identical draw counts, submitted vertices, primary rebuilds, roof rebuilds and mesh rebuild counts.

| Completed frame, ms | Before median / p95 / p99 / max | After median / p95 / p99 / max |
| --- | --- | --- |
| Workshop, architecture enabled | 14.930 / 20.706 / 21.582 / 22.131 | 14.627 / 19.550 / 22.274 / 23.681 |
| Independent yard, architecture enabled | 12.650 / 14.970 / 16.497 / 18.917 | 12.068 / 14.250 / 14.989 / 15.863 |
| Overlapping depths, architecture enabled | 22.321 / 26.345 / 28.990 / 30.085 | 21.754 / 25.171 / 25.775 / 26.590 |
| N4 window pacing | 9.966 / 17.088 / 22.595 / 27.284 | 10.026 / 16.473 / 24.250 / 37.630 |

The originally published N5 two-depth median/p95 was 19.409/23.015 ms. The paired N5 rerun here measured 22.321/26.345 ms. The table uses that contemporaneous baseline. The two-depth scene submitted a median 555.5 draws and 253,191 vertices. Its local authored update took a median 1.492 ms before and 1.523 ms after. All 60 enabled field edits rebuilt one facade mesh each, with zero primary or roof rebuilds. The N4 window uploaded 21 sampled textures across 360 frames. The largest live visibility index in the N5 replay was 196,608 bytes. The timing distributions include spatial, organization, attachment, framing, infill, boundary, mask, UV, layout, upload, submission, wait, presentation and total time. A single pair of runs cannot establish that the small warm median changes will persist. N4's worst frame and the workshop's upper tail increased. [N5 before](../../assets/history/n6/before-frames.csv.gz) · [N5 after](../../assets/history/n6/after-frames.csv.gz) · [N4 before](../../assets/history/n6/n4-before.csv.gz) · [N4 after](../../assets/history/n6/n4-after.csv.gz) · [Stage distributions](../../assets/history/n6/distributions.csv) · [Connected-edit samples](../../assets/history/n6/connected.csv)

## 12. Visual regression

The Vulkan overview and close view of each of 14 original fixtures matched the baseline at every decoded RGB position. Together the 28 frames cover 14,112,000 pixels, including pierced castings, glass, portal receivers, nested rooms and overlapping depths. Comparison used lossless images before any WebP export. The report records each frame's dimensions, difference count and both SHA-256 values. These comparisons preserve established output. Artistic approval of the architecture and materials remains with the user. [Per-frame hashes](../../assets/history/n6/pixels.csv) · [Comparison utility](../../tools/legacy/compareEditing.py)

## 13. Memory and history

The controlled 2,000-drag session moved one reservation in a document with 200 authored reservations, then restored every revision. The historic editor reached 44,136 KiB peak RSS. The final editor reached 5,504 KiB. Both paired executables used the same GCC optimization for the session and a Debug core. This isolates authored history without generated geometry. Common drags retain compact copies of the original and final metric values. Undo avoids subtracting floating-point displacements. Large paths, groups, topology and other compound revisions use full authored snapshots, with at most 64 hot full revisions per direction. Older ones spill to the session's temporary storage. Disk or validation errors abort the transaction. Compact history descriptors grow with edit count. Temporary storage can grow with full revisions and interrupted processes may leave a session directory.

A disk-only experiment for old full snapshots used 18,196 KiB and reported 371,720 filesystem output blocks for the same interaction. The final compact movement path avoids this repeated serialization. Render benchmarks reported process high-water marks of 107,616 and 111,516 KiB. Estimated material allocation fell from 75,900,120 to 54,958,392 bytes. The Full HD color/stencil estimate remained 16,588,800 bytes. A process peak includes earlier scenarios and the driver. [Before](../../assets/history/n6/history-before.log) · [After](../../assets/history/n6/history-after.log) · [Disk experiment](../../assets/history/n6/history-disk-experiment.log)

## 14. Incremental build investigation

In an isolated N5 checkout, a stable layout change rebuilt all eight recorded header consumers for Foundry and the editor test, and the reconstruction test passed. In a controlled CMake/Ninja 1.10.1 compiler run, a second layout edit occurred after preprocessing and before object emission. The correct header was in the depfile. The next incremental invocation reported no work and retained the earlier 712-byte layout. A stable header timestamp change rebuilt the object and reported 736 bytes. The experiment identifies a reproducible race consistent with N5; the original N5 build has no timestamp trace proving the same cause. The verification wrapper compares input timestamps and sizes across compilation, retrying cleanly on changes. During this phase it detected an edit to the coverage probe and completed an 83-step clean retry. Ordinary stable incremental builds continue to use Ninja's dependency graph. [Consumer list](../../assets/history/n6/header-rebuild.log) · [Controlled race](../../assets/history/n6/mid-build-layout.log) · [Build wrapper](../../tools/legacy/verifyBuild.py)

## 15. Automated regressions

All 14 CTest cases passed in both Linux Debug (199.37 s) and Release (291.84 s). CTest covers all 27 protected organic fingerprints, all 60 locked architectural cases, metric transforms and deterministic seeds, document compatibility, renderer reconstruction and the recorded native yard. Additional checks cover exact source vertex metadata, multi-owner transactions, 140 old Undo/Redo revisions, missing axes, merge and split, incompatible roles, independent frame reuse and persistence across save/reopen. [Build and test results](../../assets/history/n6/checks.txt)

## 16. Code quality

Both clean builds completed with GCC warnings treated as errors. The formatting and naming/braces checks passed. All six selected AddressSanitizer and UndefinedBehaviorSanitizer suites passed with leak detection enabled, followed by a successful repeat of the two affected document and recorded-yard suites. The shared core owns eligibility, identity and serialization. Foundry owns the transaction, archive, selection and contextual UI. The renderer owns device resources and the transparent color cache. Public header contracts document units, dependencies, lock scope and lifetime. Code review separated region and owner inspectors from workspace composition and retained one set of contextual controls with per-option tooltips. [Quality review](CODE-QUALITY-REVIEW.md) · [Compiler, formatting, naming and sanitizer checks](../../assets/history/n6/checks.txt)

## 17. Known limits

A deck must advance horizontally by at least 0.025 m per vertex. Vertical segments and reversals have no valid tread representation in the approved planner. A change to one member of a connected assembly may require the entire component's union. Extremely large profiles or groups retain the existing explicit organic budgets. Boundary edits belong to the containing room, portals to their crossings and frames to their bearings. Locks do not freeze coordinates. A changed bearing axis or section ordinal can make a visually familiar field unresolved. Synchronous cold structural framing remains visible in edit times. In a 24-route connected stress case, each of 24 single-coordinate edits rebuilt the connected casting and retained the remote assembly. Median dependency, generation excluding union, and union were 0.105, 4.546 and 49.532 ms. The repeated Full HD two-depth workload exceeds 16.67 ms on this adapter.

## 18. Windows

Windows x64 compilation, input, filesystem and hardware rendering remain pending explicit verification. The checklist covers temporary history, overwrite, Unicode keys, fractional DPI and GPU sampling. [Windows verification](WINDOWS-VERIFICATION.md)

## 19. Implementation choices

N6 uses a role lock and optional aperture suppression at a verified architectural field. Local variation controls the sampled opening profile. Structural variation retains the shared assembly seed semantics. Ctrl+click means authored group translation. Insert midpoint splits the segment following the selected vertex, or the preceding segment at the end of the route. Full snapshots spill after 64 revisions; short single-route geometry changes use compact history up to 32 vertices. Those thresholds affect storage strategy only.

## 20. Readiness for N7

Metric authoring, explicit intent, reversible transactions, stable owners and local dependency diagnostics provide a verified basis for grounded terrain. Industrial fields keep their specialized constraints. The measured Full HD graphics budget and cold framing costs remain open, and terrain needs its own profiling scenario before additional visual load can be accepted. The industrial architecture and its materials await artistic review. N6 ends at this evaluation point.

### Reproduction

Use the pinned Linux SDK. Configure Debug and Release with `-DCMAKE_CXX_FLAGS=-Werror` and `-DRIOT_REFERENCE_NODE=/snap/code/current/usr/share/code/code` on the verification machine. Use another compatible Node launcher where appropriate. Capture each revision in a separate output directory on the same adapter. For the baseline, configure a separate checkout of `d227c9a` with the same SDK and substitute `before` for `after` in the three capture destinations. Both revisions use the original N5 yard. The coverage, connected-edit and history probes operate on the native implementations.

```sh
python3 tools/verifyBuild.py build/linux-release
ctest --preset linux-release
build/linux-release/architecture_probe bench tests/fixtures/architecture.json /tmp/n6/after docs/n5/bearing-yard.foundry.json
build/linux-release/architecture_probe gallery tests/fixtures/architecture.json /tmp/n6/pixels-after docs/n5/bearing-yard.foundry.json
SDL_VIDEO_DRIVER=x11 build/linux-release/window_pacing /tmp/n6/n4-after.csv 360
python3 tools/compareEditing.py /tmp/n6 /tmp/n6/summary
build/linux-release/architecture_probe coverage tests/fixtures/architecture.json /tmp/n6/coverage.csv
build/linux-release/advanced_authoring > /tmp/n6/connected.csv
cmake --build --preset linux-release --target history_probe
/usr/bin/time -v build/linux-release/history_probe
python3 tools/advancedWindow.py /tmp/n6/recording --nested
```
