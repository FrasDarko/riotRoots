# bipedShell

`prkos::bipedShell` builds an editable skin around a `biped::Body`. It uses `construction`, `math`,
`model`, `rig` and `biped`. Only the reader uses JSON.

```cpp
#include "prkos/procgen/bipedShell/shell.hpp"

using namespace prkos;
const biped::Body body(biped::defaultBodySpec());
const auto design = bipedShell::read(folder / "sections.json");
auto reference = bipedShell::study(design);
auto cm = design.cm;
cm.waistWidth *= .97f;
cm.bootHeight += .5f;
auto model = bipedShell::build(body, design, cm);
```

`study` reproduces the closed reference volumes in metres at 180 pixels per metre. `build` fits
the same sections to the body's bind pose. Keep its result until the body, design or shape changes.
Each frame the caller supplies the solved pose to `character::BipedSkin`, which animates the hands
and crest along with the body. Neither the source sections nor the body are changed by an edit.

## Section format

See [Model D](../../../assets/characters/batter/skins/model-d/) for the full template and coordinates.
The file holds `units` (`V16 px`), a `palette` of six-digit sRGB colours and a `parts` array.
Each named part has a palette key (`material`), `sides` (3 to 128) and at least two `rings` ordered
by increasing height. A ring is `[height, centreX, radiusX, rearZ, frontZ]`. The mesher joins
successive ellipses and batches them by material. `ModelBuilder` linearizes the colours once.

Part names select attachments. Preserve the template names when editing the sections.
The waist, `belt` and `buckle` move with the pelvis. The fitted `shorts` join `L_hem` and `R_hem`
along one shared seam and blend into the thighs. The hands are single closed surfaces rigidly
attached to the hand bones. The torso and limbs follow cubic profiles that preserve extrema
at the authored rings. `abdomen` blends into the spine, `top`
sets the vest and patch surface, and the head carries the visor, eyes and crest.
`study` keeps the five original leaf sections. In the fitted version `leaf0` supplies the material
and cross-section resolution for a fan of nine blades. Each pivots on the mask and follows the
existing hair bend. Two reach forward, one stands upright and six sweep back to the nape.
L and R
always mean anatomical left and right. Upper and lower limbs fit their own joints. The
boot cuff follows the shank while the sole bends at the ball of the foot.

## Measurements

`measurementsCm` holds the 25 fitted dimensions as lengths in centimetres. Use `dimensions`
for the file keys, UI labels and pointers to the fields in `Measurements`. The original V16
rings describe the contours inherited by this fit. Changing a measure needs no ring edits.
A V16 file without the measurements still works with `study`.

| Measurements | Meaning |
| --- | --- |
| `waistWidth`, `hipWidth`, `thighWidth` | Full widths, measured across a single leg for the thigh |
| `seatDepth` | Distance from the hip axis to the back of the shorts at the fullest ring |
| `frontDepth`, `backDepth` | Distances from the centre of the waist to the front and rear surfaces |
| `chestWidth`, `chestDepth` | Outer dimensions of the vest at the chest |
| `upperArmWidth`, `forearmWidth`, `calfWidth` | Widths at the fullest ring of each segment |
| `handWidth`, `handLength` | Breadth of the closed palm and distance from wrist to its end. Each hand moves as a single piece on the hand bone. |
| `maskWidth`, `maskHeight`, `maskDepth` | Width and depth at the brow, height from chin to crown |
| `crestHeight`, `crestWidth` | Height above the crown and lateral span of the tips |
| `crestFront`, `crestReach` | Reach from the head axis towards the forehead and towards the back of the head |
| `vestLength` | Drop of the hem from 2 cm above the shoulder pivot |
| `beltRise`, `shortsLength` | Height of the top of the belt above the pelvis and drop from there to the cuff |
| `bootHeight`, `bootWidth` | Height from the ground to the rim and width at the rim |

Pass a copy of `design.cm` to `build` to preview changes. Each field is limited to ±5% of its
authored value. Change `measurementsCm` in the file to author a different base. Adjacent sections
share the same profile at seams. None of these dimensions alter bone lengths or item sockets.
