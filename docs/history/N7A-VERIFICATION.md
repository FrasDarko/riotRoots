# N7A · Grounded natural terrain geometry

Foundry 0.9.0 generates five geological interpretations from the same ten open walking lines. The comparison includes the complete orthographic frames, their diagnostic counterparts, two additional documents and a capture of the interactive inspector. Geometry is ready for silhouette review. [Native gallery](../../assets/history/n7a/GALLERY.md) · [Full-size comparison sheet](../../assets/history/n7a/comparison.png)

## Reference review and fixture

The reference package was inspected at `references/naturalTerrain`. The English working specification records confirmed requirements, technical choices and open decisions for each of its seven concept boards, the authored diagram and the accompanying text. N01 governs the visual direction. N02 varies the rock-to-void balance, N03 emphasizes supported elevated shelves and N04 shows stacked lines and discontinuous banks. H01 supplies the later depth direction. R02 and R08 informed asymmetry and continuous joins. [English specification](NATURAL-TERRAIN.md) · [Original package checksums](../../assets/history/n7a/reference-sha256.txt)

The checked conversion uses `x = (diagramX − 60) / 25` and `y = (diagramY − 287) / 25` metres. All 37 original vertices and ten stable IDs matched the supplied JSON in their original order. The empty main-ground intervals span 3.2 m and 3.0 m respectively. Three explicit primary banks and seven explicit elevated routes use the same file for every reference capture. Other documents exercise inferred roles, descending point order, negative coordinates, a 1 cm horizontal step, roughly 20 m of relief and protected passages. [Reference input](../../assets/terrain/land.json) · [Ravine](../../assets/terrain/ravine.json) · [Escarpment](../../assets/terrain/escarpment.json)

## Representation and common grammar

The shared core constructs metric rock directly from cross sections. A geometric station consists of the exact interpolated walking height, the basal rock edge, an asymmetric cavity ceiling and floor, and two limits of an optional intervening ligament. A branch can attach to either wall as it crosses an opening. Consecutive corresponding intervals form convex strips submitted as triangle pairs. A second set of bent cross rows describes each elevated buttress. When a query lands on an authored station, the sampler returns the original binary64 Y directly. This avoids endpoint round-off during interpolation. A through opening has an explicit semantic strip that the clean view skips. A recessed chamber has a geometrically bounded inner face. [Public contract](../../riotEngine/procgen/legacyTerrain/include/riot/procgen/legacyTerrain/terrain.hpp) · [Geometric construction](../../riotEngine/procgen/legacyTerrain/src/geometry.cpp)

- **Roof and bed.** The upper boundary samples the authored segment and includes every original corner. The local bank thickens under a rise by sampling the lower ground within 6 m. Slower changes in bed depth and shorter erosion shoulders shape the exposed underside. Free edges taper within their own route. At an elevated lip the bed thickens around the actual receiving buttress.
- **Openings.** Locally seeded, offset abutments partition the horizontal profile. If `v` is the skewed position in one interval and `w` its effective width, the lens factor is `max(0, 1 − ((2v−1)/w)²)^p`. A variable exponent, tilted middle, unequal roof and floor amplitudes and metric erosion displace the boundaries. In a branching formation a sloping band of rock passes through the lens and joins the exterior rock. Its slope can reverse between intervals.
- **Tessellation.** Intermediate stations use a 0.06 m world lattice plus authored vertices, receiving corners, protected boundaries and the exact ends of each 8 m section. Adjacent sections evaluate the same world function at their shared station. Very short authored segments retain their separate corners. The bed samples and gallery resolution have independent units.
- **Alternatives.** A single industrial contour union would process a much larger connected casting and would import bearing and deck rules specific to industrial structures. A dense 2D distance field also spends samples throughout large empty vertical areas. The strip representation makes exact walking edges and through openings straightforward, and storage scales with represented geometry. Its main cost is limited topology in any one section. A sparse implicit patch remains a possible later choice for a junction that this grammar cannot express.

| Interpretation | Change to the common rock body |
| --- | --- |
| Compact | Thick rock and low aperture amplitude make the hill read as one bank. Isolated shallow recesses retain inner walls. |
| Natural Bridges | A broad lens removes a large portion of the bank between irregular abutments. Roof thickness and basal rock remain independently variable. |
| Branched | Large lenses divide around sloping, variable-width ligaments. Compatible elevated buttresses can fork and rejoin. |
| Cavernous | Larger enclosed cavities select a recessed face or a through opening per aperture. Very thin placeholder ribs are omitted. |
| Mixed | Continuous local variation controls width, opening height and rib strength. A single bank transitions between solid and perforated regions. |

## Grounding, protected space and collision

The shared planner sorts route spans and visits actual overlaps. A declared main bank is geological land. Auto uses relative height at the midpoint of an overlap. An explicitly elevated line needs an already grounded receiver below it. The planner tests contacts and local sweep, considers alternate positions and narrows the buttress when appropriate. Its crown and foot conform across their width to the receiving profile, including interior changes of slope. The final contact points must fall inside the actual rock strips. If a receiver fails, its dependent chain is invalidated. An unresolved route retains its original coordinates and reports a reason in **Why?**. [Support planning and regional cache](../../riotEngine/procgen/legacyTerrain/src/land.cpp) · [Sloped contact regression](../../riotEngine/tests/terrainTests.cpp)

All rock for a main bank stays inside its own horizontal extent. A buttress uses the common interval of the shelf and its receiver. Lower walking profiles limit the foreground shelf thickness. Explicit reservations displace the underside or reject the construction. Conservative per-quad bounds can reject a near miss. The ravine shows a protected rectangle under an open part of the bank. A separate test reserves all viable support paths and confirms that the elevated route remains unresolved. The diagnostic collision table preserves the original positions and direction with a grounded flag. Decorative edges, recesses, supports and the diagnostic ruler contribute zero collision segments.

## Inspection and determinism

Start `./build/linux-release/foundry --terrain`. Choose **1–5** for interpretations, pick the view or type an unsigned seed and press Enter. **Why?** or F1 opens the recorded ownership chain. Pan with the middle button or arrows, zoom with the wheel, and press Home to fit. The inspector shares the native SDL compositor, ImGui controls and orthographic camera. Navigation and changing overlays read cached geometry. The Vulkan capture logged identical centre and scale for all twelve reference views. In a separate live window, switching 1 → 4 changed the rock, F1 displayed the actual unresolved shelf, entering seed 144 changed the rock, a right-arrow pan changed the camera and Home restored its fit. [Interactive window](../../assets/history/n7a/images/inspector.png) · [Interaction trace](../../assets/history/n7a/interaction.log)

The approved industrial generator supplies no terrain-specific rules. The terrain uses the common UTF-16 ID decoder and local seed function with a versioned land domain. The reference tests compare every generated strip from two independent runs for all five styles and seeds 7, 37 and 144. They check both physical attachment witnesses for every supported shelf, exact authored coordinates, visible gaps, through and recessed areas, unchanged cache handles and shared section boundaries. A separate 64-seed sweep of all five fixture interpretations grounded all 3,200 route instances. Targeted edits agree with fresh reconstruction, including reordered input. Stable IDs belong to authored owners. Body sections use the owner plus the world section index. Individual sampled triangles and apertures have no persistent user override identity.

## Local editing and performance

Full document input is validated and grouped by overlapping X spans. A height-only edit stages only its horizontal component. An 8 m body section has a profile halo, local reservations, overlapping lower lines, endpoint taper, bearing position and seed in its reuse signature. The changed component rechecks its support graph and publishes the affected geometry. Independent components keep their mesh objects. A long uninterrupted bank still incurs component-level validation and signature traversal. A change to X topology or reservations currently uses the full update entry point with local mesh reuse.

The benchmark alternated 101 fresh builds and 101 committed height edits at different positions for each scenario. It used the Linux Release build with GCC 11.4.0 on an Intel Core i5-5200U. The projection column measures the same CPU strip-to-SDL-vertex preparation used in Foundry at 1920 × 1080. It includes visible-section rejection and buffer filling. It excludes GPU drawing and presentation. CPU time columns below give **median / p95 / p99 / maximum** in milliseconds. RSS is the peak resident size of the individual benchmark process in KiB.

| Scenario | Routes / input vertices | Cold generation | Local edit | Cold projection | Peak RSS |
| --- | ---: | --- | --- | --- | ---: |
| Reference | 10 / 37 | 1.599 / 1.774 / 1.910 / 2.041 | 0.517 / 0.745 / 0.858 / 0.918 | 0.134 / 0.334 / 0.757 / 0.798 | 5,976 |
| Continuous 1.28 km bank | 1 / 1,601 | 19.625 / 21.140 / 23.914 / 25.474 | 1.094 / 1.432 / 1.634 / 1.700 | 0.131 / 0.350 / 0.717 / 1.629 | 14,464 |
| Bank with 50 ledges | 51 / 421 | 9.864 / 11.112 / 13.457 / 14.236 | 1.511 / 1.900 / 2.193 / 2.502 | 0.215 / 0.333 / 1.217 / 1.248 | 9,900 |
| 60 independent banks | 60 / 1,140 | 8.776 / 11.400 / 12.724 / 14.441 | 0.203 / 0.341 / 0.372 / 0.378 | 0.058 / 0.094 / 0.276 / 0.322 | 10,880 |
| 150 three-level shelves on one bank | 151 / 621 | 17.446 / 22.146 / 28.099 / 31.294 | 4.478 / 5.637 / 6.941 / 7.693 | 0.311 / 0.513 / 0.969 / 1.840 | 11,420 |
| 60 banks at 100 km intervals | 60 / 1,140 | 8.332 / 14.834 / 16.783 / 32.913 | 0.216 / 0.381 / 0.514 / 0.537 | 0.050 / 0.123 / 0.168 / 0.690 | 11,068 |

For the reference, median cold validation, planning, support construction, geological cross-section construction and mesh assembly took 0.018, 0.104, 0.305, 1.039 and 0.112 ms respectively. The result held 4,932 strips in 18 body sections and seven supports, with 524,264 bytes of mesh capacity. The continuous bank had 81,410 strips and 9,104,000 bytes of mesh capacity. A local edit rebuilt at most three of its 160 sections. Both groups of 60 banks occupied 120 sections regardless of the empty distances between them. The full distributions include exclusive stages, strip counts, visibility, buffer capacities, and direct and reused work. Process RSS includes allocator and executable overhead. Each tail uses the nearest-rank percentile. The terrain benchmark ran on a shared development host. Host scheduling affects tail timings. Production gameplay frame rate requires a separate measurement. [All stage distributions](../../assets/history/n7a/distributions.csv) · [Raw samples and per-process peaks](../../assets/history/n7a/measurements) · [Benchmark source](../../foundry/tests/probes/terrainProbe.cpp)

## Industrial controls and engineering checks

The existing industrial benchmark ran native cases A and D over 31 retained samples. Their median full-generation times were 3.219 and 16.036 ms. The 24-edit N6 connected test again rebuilt the affected industrial assembly and reused its remote neighbour. Its union median was 47.644 ms in this run and 49.532 ms in the N6 record. Both measurements include normal host scheduling. The industrial generator sources and locked fixtures have no changes from N6. [Industrial stage timings](../../assets/history/n7a/industrial-benchmark.txt) · [Connected industrial edits](../../assets/history/n7a/industrial-connected.csv) · [N6 control](../../assets/history/n6/connected.csv)

All 15 CTest cases passed in Linux Debug (191.18 s) and Release (199.27 s). All 27 approved industrial fingerprints and 60 architectural cases matched. The project formatting target passed. Naming, braces and documentation diagnostics passed on the changed C++ units. The terrain invariants also passed under AddressSanitizer and UndefinedBehaviorSanitizer with leak detection enabled. [Verification results](../../assets/history/n7a/checks.txt) · [Code-quality review](CODE-QUALITY-REVIEW.md)

## Acceptance and remaining limits

| Package case | N7A evidence and status |
| --- | --- |
| T01, T02, T03 | Ten walking-only inputs, five distinct front-rock areas and two exact main-bank gaps. Full-frame and diagnostic comparisons are available. Artistic approval is pending. |
| T04, T05 | Initial elevated and stacked supports demonstrated on all seven fixture ledges. A tight two-level test verifies free foreground clearance. Difficult routes and shared supports continue in N7B. |
| T06 | Through openings and recessed faces are geometrically distinct. Reserved space was checked against generated rock. Character traversal awaits the actual controller. |
| T07 | Adjacent chunk boundaries have identical material intervals. Material continuity awaits N7D. |
| T08 | An actual side-view Foundry camera, reversible pan/fit, untextured geometry and a 1.75 m metric ruler are verified. Runtime character contact is deferred. |
| T09, T10 | Foot contact and independent walking-surface depth belong to N7C and later runtime verification. |
| T11–T13 | Painterly materials, independent vegetation and production lighting have separate owners and later acceptance. |
| T14 | Metric sampling, long connected formations, large empty intervals and local edits measured. Textured scale and production load remain open. |
| T15 | A declared or inferred land root is required. Unresolved explicitly elevated routes have no generated rock. |

Walkable profiles may run in either horizontal direction, with arbitrarily close distinct representable X values. A vertical segment or X reversal cannot be sampled by this first cross-section representation. It is retained and marked unresolved. A single elevated route currently selects one direct parent, with an optional second lobe on the same buttress. Auto classification and conservative clearance tests are insufficient for some crossing or offset surveys. A main ground declaration is the physical land evidence; its finite illustrated bed is a local geological section. The grammar does not establish a geotechnical stability proof or a character trajectory.

The scale, 8 m chunk length, 0.06 m longitudinal sampling, 6 m profile halo, candidate fractions, aperture grammar, diagnostic colours and stand-alone inspection schema are implementation choices. None establishes a new artistic or gameplay canon. Windows compilation, DPI, input, Unicode loading and GPU behaviour await an explicit Windows run. [Windows checklist](WINDOWS-VERIFICATION.md)

**Recommended N7B scope.** Review the gallery, then refine contact and branching silhouettes, several-bearing ownership, taller offset formations and the cases where vertical or folded profiles need a local junction representation. Preserve the fixture and use new measured inputs for each extension. N7A ends with geometry available for user evaluation.

### Reproduce on Linux

```sh
python3 tools/verifyTerrain.py fixture
python3 tools/verifyBuild.py build/linux-debug
ctest --test-dir build/linux-debug --output-on-failure
python3 tools/verifyBuild.py build/linux-release
ctest --test-dir build/linux-release --output-on-failure
python3 tools/verifyTerrain.py benchmark --output /tmp/land-measurements
python3 tools/verifyTerrain.py gallery --output /tmp/land-gallery
./build/linux-release/foundry --terrain
```
