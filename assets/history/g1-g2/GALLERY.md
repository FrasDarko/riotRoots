# RIOT Engine · G1 and G2 visual review

Start with the four rows below. Each row shows the original painting, its traced reference silhouette, the parametric rock captured in Foundry, and the trace in turquoise over that capture. The isolated root closes at the last visible attachment points. The contact plate shows how it joins an actual bank.

![Four reference-to-native comparisons](selected-reproduction.jpg)

| Review | Contents |
|---|---|
| [G1 reference atlas](reference/atlas.jpg) · [Motif catalog](../../../docs/history/G1-REFERENCE-GEOMETRY.md) | Original crops and annotated studies G01–G12, plus a second broad-cap study. [Editable SVGs and crops](reference) · [Normalized landmarks, profiles, curvature and source regions](reference/traces.json) · [Proportions](reference/proportions.csv) |
| [Previous N7 beside reference motifs](reference/previous.jpg) | The actual earlier [Needles](../n7-revision/selected/wind-needles.png), [Fork](../n7-revision/selected/wind-fork.png), [Span](../n7-revision/selected/wind-span.png) and [level](../n7-revision/geometry/level.jpg). |
| [A/B/C comparisons](reference-reproduction.jpg) · [Native crops, masks and overlays at full size](reproduction) | Twelve native captures at four matched cameras. [Overlap and profile errors](reproduction/scores.csv) · [Width profiles](reproduction/profiles.svg) · [Geometric decisions](../../../docs/history/G2-PARAMETRIC-STEMS.md) |
| [24 clean silhouettes](variations.jpg) · [Full-size clean PNGs](clean) | Six rows show short, medium, tall, wide, narrow and hillside formations. Across each row the cap slope, receiver interval, offset and seed change. |
| [24 diagnostic views](diagnostics.jpg) · [Full-size diagnostics](diagnostic) | Amber walks, cyan waist, pink root interval and six 1.75 m proxies. [Live Foundry inspector with Why?](diagnostic/inspector.png) |
| [Three grounded integrations](ground-contacts.jpg) | An approximately flat bank, an inclined receiver and a toe on the side of a broader rock mass. Clean and diagnostic views share a camera. |
| [Verification](../../../docs/history/G2-VERIFICATION.md) · [Authored inputs](../../terrain/stems) | [Raw CPU samples](measurements/samples.csv.gz), [percentiles](measurements/summary.csv), [tangent measurements](measurements/landmarks.csv) and [industrial pixel checks](measurements/industrial.csv). |

From the Native checkout, launch the same executable used for the captures.

```sh
./build/linux-release/foundry --stem-file docs/g1-g2/inputs/tall.json
./build/linux-release/foundry --stem-file docs/g1-g2/inputs/hillside-4.json --view diagnostic
```

Press **1**, **2** or **3** to compare the constructions without moving the camera. **Isolate stem** exposes the closed root section, **F1** opens Why? and **Home** frames the study. Open any of the 28 JSON files in the same way.
