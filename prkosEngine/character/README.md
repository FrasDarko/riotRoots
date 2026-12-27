# character

A body and a skin together. `motion/rig`, `motion/biped` and `motion/crawler` know how a character is
posed and `model` what a mesh looks like; this module makes the second follow the first, and finds the
skins on disk. Changing how a character looks is choosing another folder: no skin is registered in code.

| Header | Gives you |
| --- | --- |
| `prkos/character/skinBinding.hpp` | `SkinBinding`: matches a model's joints to a rig's bones and turns a solved pose into the `Palette` the renderer skins with (`SkinPose`) |
| `prkos/character/bipedSkin.hpp` | `BipedSkin`: a biped's skin with its fingers and crest driven from the pose; `itemPose` (a held item's model along its attachment) |
| `prkos/character/crawlerSkin.hpp` | `CrawlerSkin`: a Crawler's skin following a `crawler::Pose` - its legs, claws, gears, energy and eyes |
| `prkos/character/skins.hpp` | `SkinInfo`, `readSkinInfo`, `listSkins`: the skin folders and their `skin.json` |
| `prkos/character/skinModel.hpp` | `skinModel`: a skin's model, read from its file or made by the generator it names |

Depends on: `math`, `model`, `rig`, `biped`, `crawler`, `figures`, `bipedShell` (JSON privately). Target: `prkos::character`.

At upload, `skin.shadowJoints()` groups the spine and shoulders into one chest, the neck with the
head, each hand with its fingers and each foot with its toes. The pelvis, head and main limb
segments move independently. The Crawler uses its body, hips, femurs, tibias and feet. The surface
shadows and Aether's optical masks share these capsules. The full joint palette still animates the
visible model.

## Example

```cpp
#include "prkos/character/bipedSkin.hpp"
#include "prkos/character/crawlerSkin.hpp"
#include "prkos/character/skinModel.hpp"

using namespace prkos;

biped::Body body(biped::defaultBodySpec());
character::SkinInfo info = character::readSkinInfo(assets / "characters/batter/skins/design-b");
auto model = std::make_shared<const model::Model>(character::skinModel(info, {.body = &body}));
character::BipedSkin skin(model, body, {.jointOfBone = info.jointOfBone, .fitDirections = true});

const crawler::Rig rig = crawler::build({});
character::SkinInfo its = character::readSkinInfo(assets / "characters/crawler/skins/prototype");
character::CrawlerSkin machine(std::make_shared<const model::Model>(character::skinModel(its, {.crawler = &rig})),
                               rig);

// every frame
character::SkinPose her, it;
skin.pose(body, biped::solve(body, pose), her);     // draw `*model` with her.palette at her.originM
machine.pose(crawler::step(rig, state, input), it);
```

## What a skin has to be

A folder `assets/characters/<character>/skins/<skin>/` with a `skin.json` and either a model file
(`"model": "model.glb"`) or the name of a generator that makes the model at load time. The `batter`,
`bat` and `crawler` generators use `prkos::figures`. The `biped-shell` generator uses
[`prkos::bipedShell`](../procgen/bipedShell/) with the folder’s `sections.json`. Editors can keep the
result of `shellDesign` to rebuild it with changed measurements. A file and a generated model
obey the same contract and go through the same code. The model is in glTF space (metres, +Y up, facing +Z,
its left at +X), its lowest point on Y = 0, flat colours or textures as it likes.

**A biped** stands in the **A-pose** (`biped::bindPose`): arms 45° out to the sides, everything else
straight. Its joints carry the names of the body's bones (`pelvis`, `spine1` ... `toes_L`); `skin.json`
can rename them (`"bones": {"shank_R": "calf_r"}`) for a model made elsewhere. The same `bones` map names
the finger joints (`"index1_R": "index_01_r"`) and crest joints (`"crest1": "Hair.Crown"`) that `BipedSkin` drives,
and `"hide": ["Boca.L*"]` leaves parts of a file's model out by mesh name (props modelled into the character).
A vertex colour is averaged into its material's base colour by the loader.

How a model that does not match exactly is made to fit:

- **Joints go where the bones are.** Limbs a little longer or shorter than the body's are stretched
  onto it; the skin never floats off the skeleton.
- **Bones turn by how far they have turned since the bind pose**, so the model's own joint frames do
  not matter.
- **Another stance is turned into the rig's**: each joint is first turned so that its bone points as
  the rig's does in the A-pose (bent elbows, legs apart, a T-pose all work).
- **Joints the body has no bone for follow the joint above.** Two kinds are also driven: fingers
  (`thumb1_R` ... `pinky3_L`, modelled straight) curl with the pose and close round what the hand
  holds, and crest joints (`crest1` ...) sweep with the hair.

**The Crawler** stands in its rig's neutral stance (`crawler::neutralPose`): the body's centre above the
origin at the ride height, its +x end toward +Z, its near side (the right) toward -X, the claws spread with
their tips on Y = 0, the big lens lit. Its joints are named after what moves them (`crawlerSkin.hpp` has the
table): `body`; per leg (`LF`, `RF`, `LH`, `RH`) `hip_`, `femur_`, `tibia_`, `foot_` and the claws
`clawFore_`, `clawAft_`, `clawMid_`; the gears and rings of `figures::crawlerSpinners`, turned by the gait's
clock about their pivots; `heart`, scaled by the core's glow; `lidFront` and `lidRear`, turned away as each
eye lights up. Any other joint follows the one above it.

An authored Crawler can add a `facing` entry to `skin.json` with `clip`, `fromSeconds` and `toSeconds`.
The skin samples the clip's joint rotations as `facingDeg` goes from 0 to −180 degrees. Only auxiliary
joints use these keys. J's two arms and their paired drive gears sample that stroke with the
offset from `Pose::gaze`. Each arm swings about its root. The lamp levels itself at the gimbal
while the sleeve travels along the piston. The rig continues to place the body, legs and claws. The optional
`pulseEmission` flag lets the stage apply the core's pulse to emissive glass on the model.

Items (`assets/items/<item>/skins/<skin>/`) are models with their origin where the item starts and
their +Y along it; `itemPose` lays one along the attachment of the hand that holds it.
