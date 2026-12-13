# N7B · Geological formation gallery

Every image is a native 1200 × 720 Foundry capture with a 1.75 m ruler. Beige shows foreground rock, darker stone shows backing inside a recess, and background shows open space. Diagnostic frames mark authored routes in gold, support material in teal, verified contacts and protected rectangles in orange, and unresolved routes in red.

## Identical gameplay input, seed and camera

All four studies use **Natural Bridges**, the ten original routes, seed **37**, camera centre **(29.6, 5) m** and visible width **74 m**. The sheet contains four scaled complete frames in reading order. The linked originals retain full resolution.

![Four mass and bridge studies](comparison.png)

| Study | What to examine |
|---|---|
| [A · Existing N7A](images/study-baseline.png) | The shallow basal rock continues below the openings. The separate [pixel check](images/baseline-parity.png) uses the original N7A camera. |
| [B · Double main-land depth](images/study-double.png) | The lower bed becomes deeper while the elevated shelves and their original supports stay fixed. |
| [C · Deep geological land](images/study-deep.png) | The channel opens below its deck. Solid material widens into the two cliff shoulders. |
| [D · Adaptive formations](images/study-adaptive.png) | Relief and bank width control the mass. Exposed cliff faces have side undercuts. Short headlands can remain substantial beside longer open spans. |

## Five adaptive interpretations

These use the same camera and seed as the four studies. Compare the [compact masses](images/adaptive-compact.png), [natural bridges](images/study-adaptive.png), [branched formations](images/adaptive-branched.png), [caverns and recesses](images/adaptive-cavernous.png) and [mixed geology](images/adaptive-mixed.png). The [seed 7](images/seed-7.png) and [seed 144](images/seed-144.png) mixed views also use this camera.

## Gameplay-scale and diagnostic inspection

| Question | Native captures |
|---|---|
| Does the deck leave the channel open? | [Bridge and abutments](images/gameplay-bridge.png) · [Long authored crossing over a protected ravine](images/rift-crossing.png) |
| How do deep ground, internal arch, cave and backing differ? | [Grounded cliff](images/gameplay-cliff.png) · [Curved internal arch](images/geological-arch.png) · [Cavern with lower bed](images/cavern.png) · [Backed recess](images/recess.png) |
| Where does a cantilever or branching shelf actually bear? | [One-sided attachment](images/cantilever.png) · [Joined rock at gameplay scale](images/fork-detail.png) · [Tall offset shelves and protected chimney](images/needles.png) · [Contact coordinates](needles-contacts.txt) |
| Did a route or ravine disappear? | [Full rift, both banks and unsupported intention](images/rift-overview.png) · [Authored collision lines at the same camera](images/collision.png) · [Independent bridge bearings](rift-contacts.txt) |

The live [study selector](images/study-selector.png) exposes A–D independently of the interpretation. The [Why? panel](images/inspector.png) names the actual receivers and contact coordinates of the offset shelves.

The full camera and SDL backend output is in the [capture log](capture.log). Geometry remains under artistic evaluation. [Verification and measurements](../../../docs/history/N7B-VERIFICATION.md)
