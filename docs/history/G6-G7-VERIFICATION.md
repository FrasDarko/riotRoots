# G6–G7 · Automatic geological planning in Foundry

[Comparison gallery](../../assets/history/g6-g7/comparison.jpg) · [Nine editable v3 levels](../../assets/levels/geology-automatic) · [Support intervals and opening counts](../../assets/history/g6-g7/measurements/decisions.txt)

The planner grounded all 28 authored walks in 27 rock masses. The first six rows compare the G3–G5 studies with automatic output on the same camera. Amber lines mark authored walks and blue boxes mark protected air. The last three rows start from new gameplay layouts. Commit `07e6327` records all nine inputs before implementation. They contain no formation types, receivers, roots, apertures or per-walk overrides.

| Layout | Result to inspect |
|---|---|
| Slender platforms | Three independent G2 stems land on the irregular valley floor. |
| Broad bridge | One continuous deck clears the passage under an asymmetric roof. |
| Erosion openings | Three adjoining arches retain their webs. Air connects beneath the first hanging spur. |
| Branching levels | Two walks share a perforated stem. The eastern arm carries the summit. |
| Undercut cliff | A free tip projects over protected air. A shallow arch opens beneath the load-bearing foot. |
| Horizontal landscape | Two arches under the ridge and a perforated upper ledge. The smaller eastern arch is narrower than its G3–G5 counterpart. |
| New split ravine | The opposite banks support separate landings. The authored 8 m break stays open. |
| New offset tunnel | The roof spans the clearance box and provides a real receiver for a higher lookout. |
| New terraced seam | Three levels resolve at world X ≈ 120 m. The short isolated step receives its own stem. |

**Planning and editing.** Overlapping walks compete by vertical clearance and horizontal reach. Adjacent walks can share a stem when their elevations, available depth and intervening clearance allow a fork. Deep bands in the cap-to-floor profile supply arch chambers. Thinner bands retain webs. Receiver score ties use stable IDs. Restrained erosion affects free shoulders and roofs, tapering to zero at contour landmarks. Geometry checks reject folded rings, escaped cells, blocked routes and unverified contacts before publication.

In Foundry, open **File → Examples → Natural geological landscape**, or select **File → Use natural geology** on a new level. Draw and drag normal gameplay surfaces or reserve air. **Why?** on a selected walk identifies its rock owner, receiver, bearing interval and openings. **Separate stem** prevents local sharing. The mode, world bedrock elevation and local choices participate in v3 save and undo. Derived meshes stay out of files and history.

**Scope.** Each mass has one receiving walk or the world stratum (default Y = +12 m, configurable). Overhanging ledges need only partial overlap. The split ravine supplies two separate bank chains. None of these nine cases requires one mass to bear on two independent receivers. An unresolved walk stays editable with its reason. The planner respects reservation rectangles and explicit gameplay-layer corridor, machinery, empty-space and sky constraints. Geological and industrial generation are selected per level. A streaming caller must supply complete overlapping walks, clearances and the support chain across its region boundary. Chunk loading and runtime simulation are outside this checkpoint.

**Performance.** On an i5-5200U, 101 Release trials per operation and layout measured CPU planning, validation and mesh generation. Across layouts, cold medians ranged from 0.52 to 1.24 ms. Moving one leaf vertex by 0.031 m rebuilt one owner in every trial, with medians of 0.15–1.16 ms and the highest edit p95 at 1.69 ms. Repeating the snapshot rebuilt zero meshes, with medians of 7–27 µs. Peak process RSS was 5,248 KiB. Rendering and presentation are outside these timings. [2,727 raw trials](../../assets/history/g6-g7/measurements/generation.csv) · [Per-layout distributions](../../assets/history/g6-g7/measurements/summary.csv)

**Linux checkpoint.** Debug passed 22/22 CTests in 203.53 s and Release passed 22/22 in 145.33 s. The warnings-as-errors builds and the project-wide formatting check passed. [Debug transcript](../../assets/history/g6-g7/measurements/linux-debug.txt) · [Release transcript](../../assets/history/g6-g7/measurements/linux-release.txt)

**Verification.** Tests cover exact walk segments, positive mesh area, protected air, support chains, cold versus edited geometry, sibling grouping and a rejected local edit. Inserting a disjoint region or a route with a reserved-looking ID preserves existing mesh identity. All six manual G3–G5 captures and all 20 industrial captures matched their previous pixels. An isolated Vulkan window exercised selection, Why?, the local override, pixel-exact undo/redo, save and the industrial mode switch. [G3–G5 pixel parity](../../assets/history/g6-g7/measurements/manual-parity.csv) · [Industrial pixel parity](../../assets/history/g6-g7/measurements/industrial.csv) · [Workspace result](../../assets/history/g6-g7/measurements/workspace.txt)

**Reproduce** from the Native checkout.

```sh
./build/linux-release/foundry --open docs/g6-g7/layouts/06-horizontal-landscape.json
python3 tools/stemGallery.py planning
build/linux-release/composition_tests --automatic docs/g6-g7/layouts /tmp/geology.csv
python3 tools/stemMeasurements.py planning /tmp/geology.csv --output /tmp/geology-measurements
ctest --test-dir build/linux-debug --output-on-failure
ctest --test-dir build/linux-release --output-on-failure
```
