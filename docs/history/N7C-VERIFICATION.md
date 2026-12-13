# N7C · Geological refinement and walking-surface depth

[Matched native gallery](../../assets/history/n7c/GALLERY.md) · [Raw CPU distributions](../../assets/history/n7c/distributions.csv) · [Full HD frame distributions](../../assets/history/n7c/frame-distributions.csv)

## Review and design decisions

The rounded toe is conspicuous on all three compact banks in the N7B overview. The fork and cantilever details show a flat terminal cap protruding from the receiving trunk. The middle of the gameplay bridge is already open, so its two bearings and continuous deck were retained. The geological arch has a distinctive curved ligament; its surrounding chamber needed independent control over erosion depth. The seven reference boards and N7A–N7B captures inform these choices. H01 places the foot within a shallow surface zone, with relief behind contact and a visible edge below it. Scale comes from the authored world and the 1.75 m figure.

The **Refined** study keeps the adaptive bearing search. A sweep joining another trunk tapers over its terminal 32 percent. The trunk axis curves into the contact and its middle width varies with rise. Each link still has two tested witnesses and a grounded root. The shelf carries a haunch within a seeded neighbourhood of its actual crown. Some flat authored ledges retain a table-like silhouette. [Earlier fork](../../assets/history/n7b/images/fork-detail.png) · [Refined fork](../../assets/history/n7c/images/fork.png) · [Grounding graph](../../assets/history/n7c/needles-contacts.txt)

Deep bedrock extends by a width-dependent 14–33 m term, modulated by local exposure and slow erosion. The erodible layer has a separate local thickness. A bridge remains open to the underside, a cavern retains its independent floor, and a recess retains a backing face. Deep solid intervals have two triangles regardless of height. Main-land endpoints remain inside the authored extents even where the geological wall recedes. These dimensions, the taper and the material-free depth settings are development choices, subject to artistic review.

## Contact, visual depth and reuse

The existing metric section owns an ordered envelope at its sampled X stations. Local roof thickness, slope, distance to the cliff end and separate coarse and fine erosion fields determine the available width. Open decks and thin shelves have smaller envelopes than broad grounded deposits. Rear relief is capped at overhead routes and reservations. The front edge fits within the actual roof interval. Sampling a section endpoint uses the same metric neighbours on either side. The study controls expose 0, 23, 61 and 100 percent of that envelope; these are presentation choices, with no rebuild of underlying rock. The neutral inspector uses a single geometry submission for visible rock, backing faces and depth triangles, followed by the scale proxy and overlays.

An open physical route keeps all original vertices in original order. The shared contact query returns the segment index and upward unit normal in metres with +Y down. It handles either ordering, includes endpoints and cannot interpolate across separate owners. A neutral figure uses the grounded line vertically closest to the view centre at that X. The sheltered-floor fixture contains an authored floor beneath a separately supported roof. An excavated decorative floor by itself gives no walking contact. Core collision, neutral contact, protected-space checks and grounded dependency publication stay separate from display data.

The section builder, bearing sweep, metric interpolation, land cache, Foundry orthographic camera and existing terrain projection/benchmark were extended in place. No island, physics, controller or industrial support policy enters the depth calculation. The section identity changes for affected geometry; changing visual strength merely selects a narrower part of the immutable envelope. The geometry inspection path projects visible triangles on the CPU each drawn frame. Resident CPU mesh capacity, visible submitted vertex count and corresponding payload are reported separately. Driver staging allocation is unknown.

## Reproduction on Linux

```sh
cmake --build build/linux-release -j2
ctest --test-dir build/linux-release --output-on-failure -j2
python3 tools/verifyTerrain.py depth-benchmark
python3 tools/terrainGallery.py n7c
./build/linux-release/foundry --terrain --variation refined --formation bridges --depth adaptive
```

The raw CPU benchmark uses 101 cold and 101 edit samples per workload. Its local edits are the original probe's single-height edits. Frame runs use 120 warm 1920 × 1080 offscreen frames composited to the window after one cold frame. Draw and SDL present are elapsed CPU boundaries; the display and driver may queue work. These timings do not measure scanout or isolated GPU execution.

## Geometry measurements

Release on Intel Core i5-5200U, GCC 11.4, Linux x64. The control and refined runs use identical probe boundaries and edits. Scheduling and host contention can affect elapsed tails. See the CSVs for p95, p99 and maxima. Storage below is resident vector capacity for the geological mesh and envelope, excluding planning tables, driver objects and allocator overhead.

| Workload | N7B control cold / edit (ms) | Refined cold / edit (ms) | Depth cold (ms) | Sections rebuilt / reused on edit | Resident mesh (KiB) |
|---|---:|---:|---:|---:|---:|
| reference | 1.15 / 0.53 | 0.96 / 0.46 | 0.12 | 4 / 14 | 274 |
| long | 5.44 / 0.53 | 6.72 / 0.56 | 1.35 | 3 / 157 | 4198 |
| platforms | 4.42 / 1.05 | 4.47 / 1.05 | 0.60 | 4 / 98 | 1788 |
| connected | 19.73 / 4.30 | 20.88 / 4.60 | 1.21 | 8 / 234 | 2673 |
| independent | 3.35 / 0.09 | 4.70 / 0.10 | 0.94 | 2 / 0 | 2891 |
| sparse | 3.09 / 0.06 | 4.22 / 0.08 | 0.88 | 2 / 0 | 2906 |
| rift | 0.74 / 0.31 | 0.73 / 0.30 | 0.12 | 4 / 13 | 360 |
| needles | 0.59 / 0.46 | 0.55 / 0.41 | 0.06 | 7 / 6 | 202 |

The 1.28 km bank pays a cold per-station cost for the visible envelope. Unaffected body sections retain their pointers during local edits. The first pilot exposed avoidable work at solid shelf stations and in the historical shallow profile formula. The final builder skips the chamber calculation on refined solid shelves, avoids the shallow-depth calculation when the advanced bank replaces it, and limits overhead dependencies using metric clearance. The 150-shelf workload remains the most expensive cold support graph.

## Technical acceptance

Exact route order, IDs and vertices, deterministic ordering, positive material support contacts, two separate bridge roots, reserved clearances, adjacent section intervals, identical depth at section seams, collision separation and incremental-to-cold equality are covered by the native suites. The reference fixture has 37 vertices and 10 owners. N7B historical reference pixels match above the footer. The check includes an authored descending line under a reservation, all five interpretations at three fixed seeds and the established 64-seed adaptive control. Interactive projection does not publish collision, run a controller or change the authoritative geometry. Artistic review remains open.

Release passed all 19 CTests. Debug passed all 19 across the full run and a focused rerun. One oracle initially encountered a transient executable-access error while the probe was being relinked. Its rerun against the completed binary passed. Both final terrain tests passed in Debug and Release. ASan, LeakSanitizer and UBSan passed both terrain tests outside the tracing sandbox. The first-party formatting target, naming/braces checks on changed translation units, fixture checksums and Git whitespace checks passed. The 27 organic fingerprints, 60 architectural cases, integrated spatial survey and editor workflows remain covered. Windows and runtime gameplay verification remain pending. The technical continuation gate passed.
