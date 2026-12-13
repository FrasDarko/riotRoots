# Grounded natural terrain

## Confirmed design

The designer supplies open walking polylines. Each vertex, slope, endpoint, direction and discontinuity belongs to gameplay. A designer can describe hills, depressions, sloping or stacked shelves and separate land masses without drawing any supporting geometry. The same routes drive five geometric interpretations. Roots must reach land. Explicit passages and independent walking routes take precedence over decorative rock. Visual holes, protected passages and collision each have their own meaning.

The reference package lives at `references/naturalTerrain`. Its original Croatian documents and visual boards are the design record. This English working specification follows the written rules where a concept differs from them.

| Source examined | Decision carried into development |
| --- | --- |
| START_HERE, README_HR, TERRAIN_SPEC_HR, ACCEPTANCE_TESTS_HR and references/INDEX | Confirmed rules take precedence over proposed technical methods. T01–T15 cover several phases. |
| N01, master horizontal terrain | Use broad continuous masses, long asymmetric arch roofs, thinner off-centre rock and generous negative space. This is the primary visual reference. Sandstone colour and paint are reserved for material development. |
| N02, interpretation strips | Compare different ratios of rock and open space on identical authored lines at the same scale. |
| N03, high pillars | Automatically widen buttresses into the shelf and receiver. Slender supported land must still read as rock. |
| N04, stacked platforms and gaps | Preserve individual shelf heights and both open discontinuities. The dotted marks in the concept have no physical or visual connector in the terrain. |
| H01, walking surface crop | Contact ahead of and behind the feet belongs to N7C. A 1.75 m diagnostic ruler establishes scale for this phase. |
| R02 and R08 | Use asymmetrical load paths, branching, variable width and smooth joins. The metal trim, fittings and windows remain specific to industrial structures. |
| GAMEPLAY_INPUT JSON, SVG and PNG | The JSON contains ten walking lines. The PNG and SVG illustrate the same arrangement. None supplies a silhouette, pier, material or collision mask. |

## N7A technical choices

The inspection document uses metres, positive X right and positive Y down. Its `terrainVersion` is 1. A route has a stable UTF-8 ID, an ordered array of XY pairs and an optional role of `ground`, `elevated` or `auto`. A declaration of ground represents existing geological land. An elevated declaration needs a grounded receiver. Auto treats a profile as elevated when another profile is lower at their shared interval midpoint. Use an explicit role for ambiguous overlapping surveys. Names never determine roles. A reservation has a stable ID and rectangle in left, top, right, bottom order. The inspector accepts a standalone authored file while full v3 editing and persistence integration awaits N7E.

The example conversion places pixel (60, 287) at world (0, 0) and divides both pixel deltas by 25. The first bank spans 22.4 m and the full scene spans 59.2 m. This development scale preserves all 37 vertices, the ten original owner names and the relative elevation of all seven elevated routes. Scale, root depth and spacing parameters remain subject to evaluation. The conversion never derives the physical bed from the camera. [Reference fixture](../../assets/terrain/land.json) · [Independent ravine](../../assets/terrain/ravine.json) · [Tall escarpment](../../assets/terrain/escarpment.json)

Generation takes a 32-bit seed, an interpretation and metric geometry. Through openings reveal the background. Recesses have a distinct inner rock face. Both are visual states. The neutral collision description contains the original ordered vertices and a grounded flag. An unresolved line remains inspectable. The controller will determine one-way behaviour, wall and ceiling contact, slope limits, jump and dash traversal.

## Open design decisions and sequence

| Phase | Remaining work |
| --- | --- |
| N7B | Evaluate the delivered A–D studies, deep abutments, connected undercuts, internal arch and shared trunk contacts. [Native gallery](../../assets/history/n7b/GALLERY.md) · [Measurements and limits](N7B-VERIFICATION.md) |
| N7C | Compare the delivered metric envelopes, grounded abutments and front and rear depth treatments. [Geometry gallery](../../assets/history/n7c/GALLERY.md) |
| N7D | Review Golden, Weathered and Mineral at matched gameplay scales. [Combined gallery](../../assets/history/n7d/GALLERY.md) · [Technical verification](N7D-VERIFICATION.md) |
| N7E | Integrate natural authoring, local choices and persistence throughout Foundry. |
| N7F | Verify production-scale performance, final acceptance and platform behaviour. |

The types and numerical parameters of final collision, character motion, texture resolution, geological art, long-range support budgets and production hardware limits remain open. Vegetation, seasonal state, floating islands and gameplay time retain their existing owners. [N7A verification](N7A-VERIFICATION.md)

## Refined bedrock and contact depth

The refined study extends adaptive bedrock below the erodible formation. Broad land, a central bridge deck and a sheltered chamber floor each keep different available material thickness. For visual inspection choose **Surface depth** or pass `--depth none|minimal|moderate|adaptive`. All settings share the same measured envelope. The line through the neutral proxy's feet remains the authored contact. Rock, rear relief and the front lip share section endpoints in world metres. Only authored segments supply walking contact. [Comparison and measurements](N7C-VERIFICATION.md)

## Wind-carved revision

The user rejected the earlier deep reinforced banks and their tiled sandstone appearance. The active study permits thin stems, asymmetrical shoulders, perforated cliffs and a wider range of grounded proportions. Numerical contact and clearance checks remain mandatory. Surface depth, soil and exposure follow the revised morphology. Evaluate the matched plain contours before the three painted treatments. [Review gallery](../../assets/history/n7-revision/GALLERY.md) · [Technical and artistic status](N7-REVISION-VERIFICATION.md)
