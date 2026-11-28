# G2 · Parametric geological stems

RIOT Engine builds a single visual rock surface between an authored walking line and a grounded receiver. Foundry opens the study with the independent-contour method selected. The strongest reproduction is the tall G02 waist. The least convincing is the shallow G01 cap, where a few source pixels account for a substantial part of the visible rock. The four original crops, traces, untextured native pixels and overlays are registered side by side. [Selected comparisons](g1-g2/selected-reproduction.jpg) · [Gallery](g1-g2/GALLERY.md)

## Identical inputs, three constructions

| Construction | Shape rule | Observed trade-off |
|---|---|---|
| A · independent contours | Each side turns under its own lip, enters the waist with an inclined tangent, then flares into its toe along the bank. | Selected. Provides direct control of the direction at both ends of each transition. Handles a waist which overhangs its own root. |
| B · constrained width | Retains the lip, evaluates the adjacent intervals about a common inclined axis, and distributes each side's endpoint offset with a squared normalized parameter. Shifts lower Y with the receiver grade. | Closest overlap on three calibrations. The width law couples the tangent to the axis and can turn sharply at displaced toes. |
| C · local root blend | Retains A's upper curves. Measures the departure of the local bank from its toe tangent at 58% of the toe-to-centre interval. Adjusts the lower handles within that interval. | Marginally closest on the broad reference. Its changed handle can alter the waist tangent, and the additional shaping has little influence on the short reference. |

All three use the same seed, route IDs, two upper endpoints, contact interval, local grade and two scalar calibration fractions per reference. No traced contour enters the executable. Each method also produced valid meshes on all 24 additional input fixtures created by the gallery script. The choice of A gives priority to the direction of the two exposed joins over a small difference in binary area. The worst measured exit angle across 56 sampled toes was 19.4° in A, 171.9° in B and 50.5° in C. B can reverse the exposed tangent on strongly displaced supports even with a topologically valid mesh. The finite-segment comparison and CPU costs are in the verification report. [A/B/C on the four references](g1-g2/reference-reproduction.jpg) · [Numerical comparisons](g1-g2/reproduction/scores.csv) · [Join measurements](g1-g2/measurements/landmarks.csv)

## Construction in world coordinates

Coordinates are binary64 metres, +X right and +Y down. Platform width is the horizontal span of the supplied open walking line. Rise is measured from its middle station to the surveyed ground at the centre of the root. Horizontal displacement, local slope and unequal toe heights come from the actual input. An owner-derived seed varies the handles on each side. The aspect ratio controls nominal neck width, neck depth and lip thickness. A short, wide cap retains more rock around the waist. A tall narrow cap allows longer open flanks. On steep banks the automatic waist leaves room for the uphill lower transition.

Each flank has three cubic Bézier intervals. The first turns from the outer tip to the underside of the lip. Its exit handle is parallel to the next interval's initial shoulder handle. The second interval's last handle and the third interval's first handle share the waist tangent in A. Their lengths differ with the amount of rock above and below. Each toe's last handle lies on the local receiver tangent and points into the root interval, including when the waist overhangs the toe. On steep terrain the outgoing waist handle is shortened in its original direction to fit above the receiving plane. In the final mesh the top follows every authored vertex, and the hidden closing section follows the surveyed corners between the two toes.

The interval endpoints provide positional continuity (G0). Positive collinear handles give tangential continuity (G1) at the lip and waist in A. The exposed toe continues tangentially onto a smooth bank. A surveyed corner can have two distinct slopes. Curvature continuity (G2) would additionally couple handle lengths and adjacent shoulders. The reference shows short lips and locally angular changes, particularly on G03. Independent curvature on either side of the join was retained. The final polyline approximates the smooth portions at a fixed world tolerance. G1 trace files include sampled tangent angles and signed curvature. [Reference study](G1-REFERENCE-GEOMETRY.md) · [Curve evaluation](../include/riot/metricCurve.hpp) · [Geological construction](../src/terrain/rockStem.cpp)

## Input, ownership and available space

| Field | Meaning |
|---|---|
| `routes` | Terrain v1 routes, exactly one elevated walking line and one grounded receiving line with distinct persistent IDs. Both directions of monotonic X are accepted. The caller retains the original order and coordinates. |
| `reservations` | Existing protected metric rectangles. Intersection, enclosure or contact rejects the candidate. |
| `stemStudy.rootX`, `rootWidthM` | Centre and full horizontal extent of the required receiving interval, in metres. Both toes must fall on this owner. |
| `seed` inside `stemStudy` | Unsigned local seed, default 37. The stable route ID pair selects the deterministic local variation. Foundry accepts an explicit `--seed` override. |
| `neckRatio`, `waistDepth` | Optional calibration fractions. Zero or omission derives that dimension from the current input. Width is a fraction of platform span, depth a fraction of centre rise. |

The available volume is bounded by both surveyed profiles, the receiver interval, each flank and the protected rectangles. The validator rejects a crossing or an unresolvable attachment and publishes its reason with empty geometry. A missing bearing, unsupported multi-route composition or genuine gap cannot create a new walkable connector. Each authored walk remains an independent path. G2 exposes a separate Foundry study entry and does not publish collision or a gameplay body. [Example document](g1-g2/inputs/tall.json) · [Public contract](../include/riot/rockStem.hpp)

## Four reproductions

IoU is intersection area divided by union area on the registered 1200 × 720 binary images. Side error is mean absolute horizontal displacement of each exposed side divided by the cap span. The table compares the minimum widths on common raster rows. The G1 source table measures the original pixels directly, so rounding can move the observed minimum by one source row. The two reference proportions are calibration inputs. The intermediate side profiles and the overlap provide the independent comparison.

| Reference | IoU A / B / C | A side error | A neck / trace width as % of span | A / trace neck depth | Remaining difference visible in overlay |
|---|---|---:|---:|---:|---|
| G01 low | .716 / .719 / .717 | 5.6% | 42.0 / 42.1 | .650 / .700 | Straight authored top excludes the domed crest. Both native shoulders turn earlier. Only 20 source pixels separate the mean tip and toe. |
| G02 tall | .756 / .775 / .771 | 2.7% | 14.5 / 15.6 | .390 / .434 | The narrow waist is visible. A's left lower flank flares sooner. The source right toe meets the bank more abruptly. |
| G03 inclined | .741 / .744 / .741 | 4.8% | 36.4 / 37.6 | .638 / .603 | The long left toe and short right contact are distinct. The native transition is smoother than the faceted source shoulder. |
| G02b broad | .755 / .754 / .757 | 3.5% | 25.0 / 25.1 | .406 / .406 | Waist height matches. The centre is displaced by 3.5% of the cap span and the longer right lower flank spreads differently. |

The 0.07 m per source pixel factor sets the size of the *authored experiments*. The paintings have no reliable common metric scale. Upper tips are joined by a straight authored segment in all four reconstructions. The visible painted crest rises above that line. The last visible flank points define an inferred root section whose hidden depth is uncertain. Clean comparisons isolate that section, and the integration plates show how it disappears in the surrounding bank. [Source measurements](g1-g2/reference/proportions.csv) · [Width against normalized depth](g1-g2/reproduction/profiles.svg) · [Registered flank samples](g1-g2/reproduction/profiles.csv) · [Per-method overlays](g1-g2/reproduction)

## Generalization, reuse and limits

The additional 24 inputs use automatic proportions, three-point authored caps, six width/height families, positive and negative offsets, tilted receivers and distinct seeds. The six rows of the atlas show short, medium, tall, broad-cap, narrow-cap and hillside cases. Each row varies its support placement and the available height on the two flanks. The bank is a real section from the existing compact land generator. Its surveyed surface and the closing stem interval share coordinates and solid colour. The finite bank underside visible in some wide shots is part of that test fixture. Amber marks the authored routes, cyan the paired waist and pink the actual attached interval. One diagnostic in each family includes the 1.75 m proxy at the surveyed cap. [Clean silhouettes](g1-g2/variations.jpg) · [Diagnostics](g1-g2/diagnostics.jpg) · [Three grounded contacts](g1-g2/ground-contacts.jpg)

The engine reuses terrain JSON, stable local seeds, metric profiles, walking contact, point-in-polygon tests, the shared parity-slab tessellator and the existing SDL GPU presentation. The new mathematical primitive evaluates and adaptively samples a parametric curve. Quarter, half and three-quarter chord probes catch the cubic inflection missed by a midpoint-only test. Sampling targets 0.004 m and stops at recursion depth 16 with a diagnostic on exhaustion. The tolerance controls chord deviation independently of desired neck thickness. The simple ring is checked for self-intersections, protected regions and crossings of the piecewise-linear receiver before tessellation. A single-owner cache publishes the completed mesh and reuses it until a relevant input changes.

The prototype handles one disk-shaped stem and one height-profile receiver. Overhangs on the generated sides are supported. Vertical or folded authored walks, multiple receivers, enclosed openings and interactions between adjacent generated stems need a different ownership and topology model. Secondary erosion has been deferred for the visual review. Smoothness and curvature differences remain visible in the neutral silhouettes. The selected construction, fitted metric scale, tolerance and coverage of the atlas are engineering decisions for this evaluation. Artistic acceptance rests with the user.
