# G3–G5 · Geological composition review

[Six reference crops beside the native Foundry silhouettes](../../assets/history/g3-g5/comparison.jpg) · [Full native captures](../../assets/history/g3-g5/native) · [Authored studies](../../assets/terrain/compositions)

The broad bridge has a spring span of 23.5 m and a span/rise ratio of 3.16, compared with 2.78 in the G05 reference study. The low central bridge in study 03 measures 3.22 against 3.50 for G06. Native rise uses the crown and mean spring elevation. Source measurements use the visible rim in pixels. The horizontal study captures the central arch and eastern overhang. Its shoulders are smoother and its floor varies less than the painted N01 banks. Each gallery tile vertically trims excess sky and buried rock from the full 1200 × 720 capture. The studies use independently chosen metric scales. [G1 measurements and uncertainties](G1-REFERENCE-GEOMETRY.md)

| Study | Reference | Geometry to inspect | Cold median / p95, ms | Leaf edit median, ms |
|---|---|---|---:|---:|
| [Slender platforms](../../assets/history/g3-g5/native/01-slender-platforms.png) | N03 | Three independent G2 necks rooted in two banks and a valley | 0.404 / 0.512 | 0.153 |
| [Broad bridge](../../assets/history/g3-g5/native/02-broad-bridge.png) | N01 · G05 | Offset crown, unequal spring angles and perforated haunches | 0.443 / 0.671 | 0.459 |
| [Connected openings](../../assets/history/g3-g5/native/03-erosion-openings.png) | N02 · G06–G07 | Two communicating chambers beneath a hanging rib, a low bridge and a second arch | 1.151 / 1.596 | 1.222 |
| [Multilevel fork](../../assets/history/g3-g5/native/04-branching-levels.png) | N03 · G04, G08 | Two walks share a perforated trunk. The eastern walk supports the summit | 1.129 / 1.243 | 0.319 |
| [Cliff and cantilever](../../assets/history/g3-g5/native/05-cliff-cantilever.png) | N01 · G10–G11 | Diagonal erosion cell above an open lower arch and a free projecting tip | 0.933 / 1.527 | 0.968 |
| [Horizontal landscape](../../assets/history/g3-g5/native/06-horizontal-landscape.png) | N01 · G05, G11–G12 | Inclined perforated bank, central span, low shelf and elevated eastern headland | 1.571 / 2.062 | 0.564 |

**Construction.** Independent G2 sides carry stems and forks. Sampled cubic air boundaries cut mouths into a bank or a stem. Separate tilted erosion cells leave solid webs. The shared metric sampler and parity tessellator preserve exact walks and keep holes empty. Each mass needs a continuous bearing chain to an explicit buried datum. Each owner is tessellated once after its apertures are validated. Siblings cannot overlap. Changed boundaries, invalid contacts and obstructions are checked before a new snapshot replaces the previous one.

**Measured scope.** On an i5-5200U, 101 Release trials per study and operation measured geometry updates on one thread. Moving one leaf vertex by 0.031 m rebuilt one owner in each study. Repeating the edit rebuilt zero. The horizontal study retained 656 boundary vertices, 2,268 triangles and 163,680 bytes of geometry capacity. Peak process RSS was 4,608 KiB. These times exclude rendering. [Raw trials](../../assets/history/g3-g5/measurements/generation.csv) · [Median, p95, p99 and maximum](../../assets/history/g3-g5/measurements/summary.csv)

**Verification.** Final Linux Debug and Release each passed 21/21 CTests. All five targeted ASan/UBSan cases passed with leak detection. Tests check exact authored segments, mesh area minus holes, connected air beneath the spur, protected space, support cycles, cold versus local reconstruction and rollback of invalid edits. All 12 previous G2 silhouettes and 20 industrial Vulkan captures matched their earlier pixels. An isolated Foundry window verified pan, Home, diagnostics and Why?. [Test transcripts](../../assets/history/g3-g5/measurements/tests.txt) · [G2 pixel checks](../../assets/history/g3-g5/measurements/g2-silhouettes.csv) · [Industrial pixel checks](../../assets/history/g3-g5/measurements/industrial.csv)

**Review boundary.** Authors select the receiver, bearing interval and opening extents. A fork can carry several walks and each mass has one receiver. Openings that break through a web are rejected. The six studies use confined variation at the cell lips. Further surface erosion, materials and full level integration await visual evaluation.

**Reproduce** from the Native checkout.

```sh
./build/linux-release/foundry --composition-file docs/g3-g5/studies/06-horizontal-landscape.json
python3 tools/stemGallery.py composition
build/linux-release/composition_tests docs/g3-g5/studies /tmp/composition.csv
python3 tools/stemMeasurements.py composition /tmp/composition.csv --output /tmp/composition-measurements
```
