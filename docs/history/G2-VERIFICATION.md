# G2 · Verification and measured limits

The selected independent curves reproduced four registered reference shapes and generated connected meshes for 24 further authored inputs. Across all 28 cases the median absolute angle between the last sampled flank edge and the receiving tangent was 3.84°. The largest was 19.37°, on the narrow, offset example. These angles include the finite 4 mm sampling tolerance. Each analytic A toe has an outward tangent on its receiving line. [Paired visual evidence](../../assets/history/g1-g2/selected-reproduction.jpg) · [Actual sampled joins](../../assets/history/g1-g2/measurements/landmarks.csv)

## Topology, ownership and native rendering

The automated corpus exercises all three methods on the same 28 inputs. It checks positive triangle winding, integrated triangle area against the simple ring area, exact authored top vertices and contact on the surveyed receiver. Tests cover a cubic with an inflection exactly at its chord midpoint, near-zero neck widths at 64 seeds, waist secants, reversed route order, reproducibility after a local edit and cache identity for unchanged inputs. A protected rectangle in the waist, a missing receiver, a vertical receiver and an uphill toe with insufficient space return diagnostics. The warmed cache also drops the earlier visible triangles when a newly blocked edit fails. [Regression source](../../riotEngine/tests/stemTests.cpp)

The 64 thin cases request a neck width of 0.9% of the cap span, about 5.7 cm at this lab scale. Each preserves that width. Tested surfaces use one closed boundary with an exact cap, two independently sampled sides and a root interval on one owner. An edge crossing any protected rectangle or the receiver before its toe rejects the surface. A candidate whose shoulders intersect also fails validation. The geological API returns visual triangles separately from authored routes. Position queries, grounded land, the 27 structural fingerprints, 60 locked architectural cases and the established survey/document oracles retain their existing tests and fixtures.

| Measured across 56 sides | A independent | B width | C blend |
|---|---:|---:|---:|
| Median sampled waist turn | 6.73° | 6.27° | 6.19° |
| Median exit tangent error | 3.84° | 3.14° | 3.66° |
| Maximum exit tangent error | 19.37° | 171.86° | 50.50° |
| Median outline vertices per formation | 80 | 80 | 80 |
| Maximum outline vertices | 113 | 111 | 113 |

B's largest exit error is on wide-1. Its width law can bring the visible flank back towards the rock at the toe. This matters when judging a shoulder against the adjacent negative space even if its projected area agrees with the painting. The controlled experiments use the same matched camera, count all foreground pixels and measure horizontal profile errors on rows where both flanks are visible. Areas for the inferred hidden contact are included. The four reference rows are calibration cases. The separately constructed 24-case atlas exercises transfer. The two tests answer different questions. [Comparison data](../../assets/history/g1-g2/reproduction/scores.csv) · [Clean variation atlas](../../assets/history/g1-g2/variations.jpg)

All gallery captures came from the native Linux Foundry at 1200 × 720 with SDL Vulkan on Intel HD Graphics 5500 (BDW GT2), Mesa 23.2.1. A separate Xwayland run sent keys 1–3 to the real window, confirmed changed canvas pixels for both alternative methods, restored A pixel-for-pixel and opened its Why? panel. [Interactive capture](../../assets/history/g1-g2/diagnostic/inspector.png) · [Window verification](../../tools/legacy/stemWindow.py)

## Release CPU costs

Intel Core i5-5200U, Linux x86-64, GCC 11.4, CMake 3.22.1, Ninja, C++20, Release `-O3 -DNDEBUG`. One thread sequentially requests 1, 50 or 150 owners. Each batch cycles through six authored formations with translated coordinates and unique IDs. Each trial starts empty, moves the first surveyed vertex of one rotating owner by 0.065 m, then repeats the edited input. All three methods replay the same requests. There are 101 trials per combination, 2,727 recorded operations. The steady-clock total includes cache equality, geometry construction, publication and work-counter collection. File reads, rendering and GPU submission are outside the timed loop. Percentiles use nearest rank. [Raw CSV, gzip](../../assets/history/g1-g2/measurements/samples.csv.gz) · [All stages and distributions](../../assets/history/g1-g2/measurements/summary.csv)

| A owners | Operation | Median ms | p95 ms | p99 ms | Max ms | Rebuilt / reused |
|---:|---|---:|---:|---:|---:|---|
| 1 | Cold | .086 | .130 | .148 | .185 | 1 / 0 |
| 1 | Edit | .086 | .139 | .157 | .168 | 1 / 0 |
| 1 | Warm | .000112 | .000287 | .000440 | .000526 | 0 / 1 |
| 50 | Cold | 6.291 | 8.370 | 8.580 | 8.608 | 50 / 0 |
| 50 | Edit | .144 | .256 | .314 | .329 | 1 / 49 |
| 50 | Warm | .00572 | .0148 | .0216 | .0624 | 0 / 50 |
| 150 | Cold | 18.042 | 24.070 | 24.454 | 24.933 | 150 / 0 |
| 150 | Edit | .170 | .316 | .351 | .392 | 1 / 149 |
| 150 | Warm | .0182 | .0436 | .0999 | .1018 | 0 / 150 |

| Cold batch, A | Control construction µs | Adaptive sampling µs | Validation µs | Triangulation µs | Outline vertices | Triangles | Retained outline + triangles |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | .89 | 16.47 | 39.75 | 28.22 | 79 | 264 | 25,920 B |
| 50 | 109.45 | 1,166.23 | 2,659.02 | 2,249.13 | 4,102 | 13,406 | 1,003,264 B |
| 150 | 314.67 | 3,503.83 | 7,794.24 | 6,495.93 | 12,209 | 39,772 | 2,970,928 B |

Stage values are independent medians. Retained bytes use the two vector capacities, excluding allocator metadata, input keys and temporaries. The process peak across the whole benchmark was 7,512 KiB from GNU time. C's additional local blending took median 0.084, 5.02 and 15.48 µs for 1, 50 and 150 cold owners. At 150 the median cold times were 15.62 ms for B and 15.74 ms for C. The ordered method runs and host scheduling limit small timing comparisons. A's principal cost is pairwise outline validation followed by the shared slab tessellator, which scans edges per X interval. A full 150-owner rebuild exceeds a 16.67 ms frame on this host. Local changes reuse the other 149 results. Foundry requests shape generation only on study load or a changed method. Navigation redraws immutable geometry. [Peak RSS](../../assets/history/g1-g2/measurements/peak-rss-kib.txt)

## Regression evidence and reproduction

Both Linux warning-as-error builds passed 20 of 20 CTest cases. Debug took 215.06 seconds and Release 150.57 seconds. The four targeted sanitizer cases passed in 17.80 seconds. The full suites include the native industrial and geological generators, authoring, painter registration and the immutable compatibility references. ASan, UBSan with halt-on-error and leak detection cover the new geometry, historical terrain and shared polygon tessellation. The extracted parity-slab helper also services the existing industrial façade path. All 20 production Vulkan industrial captures matched their prior decoded RGBA SHA-256 digests and dimensions. The saved Wind-carved Needles frame also matched the regenerated 1200 × 720 image in every RGB pixel (SHA-256 `39b7e632f5f303f14b0209019bb69211b844dbcb39bf47cdbaab564fb23f2116`). The 15 supplied terrain reference files and every registered geological master/map passed their recorded checksums. [CTest transcripts](../../assets/history/g1-g2/measurements/verification.txt) · [Industrial digests](../../assets/history/g1-g2/measurements/industrial.csv) · [Windows verification checklist](WINDOWS-VERIFICATION.md)

Run from the Native checkout with the repository SDK and a local Vulkan device for captures. The inspection commands operate on saved authored input, independently of the original illustrations.

```sh
cmake --preset linux
cmake --build --preset linux
ctest --preset linux
cmake --preset linux-release
cmake --build --preset linux-release
ctest --preset linux-release
cmake --build --preset linux-release --target check-format
python3 tools/studyRockReferences.py
python3 tools/stemGallery.py inputs
python3 tools/stemGallery.py compare
python3 tools/stemGallery.py atlas
python3 tools/stemWindow.py docs/g1-g2/diagnostic --nested
build/linux-release/stem_tests --landmarks docs/g1-g2/inputs docs/g1-g2/measurements/landmarks.csv
/usr/bin/time -f %M -o docs/g1-g2/measurements/peak-rss-kib.txt build/linux-release/stem_tests --benchmark docs/g1-g2/inputs /tmp/stems.csv
python3 tools/stemMeasurements.py summarize /tmp/stems.csv
```

The Windows x64 and Wine checks remain pending explicit authorization. The measured CPU work is specific to these bounded shapes and hardware. The user evaluates the neutral native geometry before any expansion to arches, perforations or branching.
