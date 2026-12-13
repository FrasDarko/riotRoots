# G9 · Automatic geological composition

Eight empty-level Foundry sessions produced 32 ordinary Surface strokes. Each session started with the geological brush. The gallery shows the previous planner on the same finished input, followed by the first stroke, an intermediate save, the final silhouette and the gameplay render at the same 34 m camera. The bottom strip shows the live editor. [Gallery](../../assets/history/g9/comparison.jpg) · [Editable v3 levels](../../assets/levels/geology-strokes)

## Why the studies looked different

The G3–G5 studies supplied roots and apertures explicitly. G6–G7 could infer some of them, but its elevated-bank rule required a span above 11 m, nearly complete overlap and **both** ends close to the floor. An ordinary level-ended platform usually missed that rule. It received a G2 stem with a foot near the middle, up to 78% of the overlap. Adjacent ground strokes had separate owners even at an exact shared endpoint. In the captured continuous-ground case they rejected each other's contacts. In the asymmetric case a folded contour cost the ridge and all three upper walks.

G9 groups walks by their supporting profile. Coincident ends can share a bank, nearby lips can share a fork below the gameplay gap, and a low shelf at the edge of its receiver can extend the cliff. Relative depth, available bearing, slope, loads, clearance and spatially seeded variation determine the width and position of the foot and whether a ridge can carry one or several openings. The existing G2 flanks, arch roofs, erosion contours and topology checks build the final rock. Each mass still seats on one receiver or world bedrock. A walk without a valid bearing stays editable and has a reason in **Why?**. [Measured decisions for both planners](../../assets/history/g9/measurements/decisions.txt)

## Native silhouette review

| Surface strokes | Observed result |
|---|---|
| Continuous ground | Three joined strokes carry one continuous bank. Pulling one endpoint back by 25 cm opens a seam down to bedrock. |
| Ground and platforms | Two high ledges retain narrow stems. The low eastern ledge continues the cliff face. Inclined contacts and unequal setbacks follow the N03 bearing study. |
| Branching levels | Two arms share one pierced trunk. The eastern arm carries another walk. Drawing the summit first reproduces the same final rock triangles. |
| Bridge and passage | A continuous raised route roofs a broad opening comparable to the N01 arch. A 2.0 × 2.5 m rectangle under the roof is clear before and after reserving it in the regression. |
| Cliffs and genuine gaps | Two banks carry opposing overhangs. A 4 m central strip remains clear down to Y = 11.8 m beneath the N04-style break. |
| Asymmetric landscape | Seed 37 gives the ridge two bays with a shared pier, as in N02, and the lower bank two enclosed openings. Seed 83 leaves one bay and one lower opening. |

The native arch walls are smoother than the N01 rock faces. Short high platforms can still look cap-shaped, particularly when their nearest viable bearing is directly below them. The gallery includes those cases for review. [Reference crops and measurements](G1-REFERENCE-GEOMETRY.md)

## Editing and compatibility

Mesh invalidation follows changed walks, bearing intervals and part parameters. A distant addition keeps existing mesh pointers, and a locally seeded outcrop survives a world reseed when its bearings still match. The variation seed uses the first crest point on a 3 m grid. Moving a crest across a cell boundary can change its shape. An edit scans the loaded walks for relationships. Rendering uses the existing caches. Existing geological saves retain their original interpretation until **Upgrade geology** is selected. Undo restores it. New saves contain only the authored inputs and the composition version.

Every saved prefix contains the expected stroke coordinates. The eight final documents match the distributed examples byte for byte. Undo removed the last branching stroke and redo restored the complete file. All eight previous-planner silhouettes matched the earlier executable pixel for pixel. The three G8.4 geological views and 20 locked industrial views also matched their recorded hashes. [Editor sessions](../../assets/history/g9/measurements/interactive.csv) · [Previous planner](../../assets/history/g9/measurements/previous-planner.csv) · [Legacy pixels](../../assets/history/g9/measurements/legacy-pixels.csv)

## Cost and regressions

On an i5-5200U, 101 Release trials per layout and operation gave cold planning and meshing medians of 0.108–1.315 ms. A 0.031 m endpoint edit rebuilt one mass in all 808 trials. The highest per-layout edit p95 was 0.385 ms. An identical update rebuilt zero meshes. Peak process RSS was 5,632 KiB. [Per-layout distributions](../../assets/history/g9/measurements/summary.csv) · [Raw trials and retained geometry](../../assets/history/g9/measurements/generation.csv.gz)

On Intel HD 5500 at 1920 × 1080, 349 navigation frames had a 12.30 ms median, 15.32 ms p95, 16.67 ms p99 and 19.49 ms maximum. Each issued 14 draws with zero mesh builds or map uploads. Four endpoint edits took 2.35 ms median on the CPU. The synchronous benchmark rendered those edit frames in 64.95 ms median including paint and presentation. Source-order and asynchronous publication checks matched their reference pixels. [Frame timing and residency](../../assets/history/g9/measurements/pacing-summary.csv) · [Raw frames](../../assets/history/g9/measurements/pacing.csv.gz) · [Vulkan device and publication](../../assets/history/g9/measurements/device.log)

The actual editor presented the five seed-83 strokes in 6.58–18.68 ms each. Their completed paint followed 87.94–491.14 ms after commit during the interactive run with concurrent builds. These are five observed edits. [First response and paint-ready trace](../../assets/history/g9/measurements/seed83-edit-timings.txt)

Linux Debug and Release each passed 26/26 tests. The targeted run passed 11/11, covering stroke prefixes and topology, exact walks, gaps, reserved passages, history, mixed environments, wall bearings and painting. The project-wide format check passed. [Debug](../../assets/history/g9/measurements/linux-debug.txt) · [Release](../../assets/history/g9/measurements/linux-release.txt) · [Targeted regressions](../../assets/history/g9/measurements/targeted-release.txt)

## Reproduce

From Native, open `docs/g9/levels/06-landscape.json` in Foundry or choose **File → Examples → Geology from Surface strokes**. To repeat the window sessions and captures on Linux with the project SDK and a Vulkan display, run the following commands.

```sh
python3 tools/geologicalStrokes.py build/g9/interactive --nested
python3 tools/geologicalGallery.py previous
python3 tools/geologicalGallery.py current
python3 tools/geologicalGallery.py sheet
build/linux-release/composition_tests --strokes docs/g9/levels build/g9/generation.csv
python3 tools/stemMeasurements.py strokes build/g9/generation.csv
build/linux-release/window_pacing build/g9/pacing.csv 360 docs/g9/levels/06-landscape.json
python3 tools/stemMeasurements.py mixed build/g9/pacing.csv --output docs/g9/measurements
ctest --preset linux
ctest --preset linux-release
```
