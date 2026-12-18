# character

A body and a skin together. `motion/rig` knows how a body is posed and `model` what a mesh looks like;
this module makes the second follow the first, and finds the skins on disk. Changing how a character
looks is choosing another folder: no skin is registered in code.

| Header | Gives you |
| --- | --- |
| `prkos/character/skinBinding.hpp` | `SkinBinding`: matches a model's joints to a rig's bones and turns a solved pose into the `Palette` the renderer skins with (`SkinPose`) |
| `prkos/character/bipedSkin.hpp` | `BipedSkin`: a biped's skin with its fingers and crest driven from the pose; `bipedBindPose` (the A-pose skins are modelled in); `itemPose` (a held item's model along its attachment) |
| `prkos/character/skins.hpp` | `SkinInfo`, `readSkinInfo`, `listSkins`: the skin folders and their `skin.json` |

Depends on: `math`, `model`, `rig`, `biped` (JSON privately). Target: `prkos::character`.

## Example

```cpp
#include "prkos/character/bipedSkin.hpp"
#include "prkos/character/skins.hpp"
#include "prkos/model/gltf.hpp"

using namespace prkos;

biped::Body body(biped::defaultBodySpec());
character::SkinInfo info = character::readSkinInfo(assets / "characters/batter/skins/design-b");
auto model = std::make_shared<const model::Model>(model::loadGlb(info.modelFile()));
character::BipedSkin skin(model, body, {.jointOfBone = info.jointOfBone, .fitDirections = true});

// every frame
biped::Solved solved = biped::solve(body, pose);
character::SkinPose placed;
skin.pose(body, solved, placed);          // draw `*model` with placed.palette at placed.originM
```

## What a skin has to be

A folder `assets/characters/<character>/skins/<skin>/` with `model.glb` and `skin.json`. The model is in
glTF space (metres, +Y up, facing +Z), standing on Y = 0 in the **A-pose**: arms 45° out to the sides,
everything else straight. Its joints carry the names of the body's bones (`pelvis`, `spine1` ...
`toes_L`); `skin.json` can rename them (`"bones": {"shank_R": "calf_r"}`) for a model made elsewhere.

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

Items (`assets/items/<item>/skins/<skin>/`) are models with their origin where the item starts and
their +Y along it; `itemPose` lays one along the attachment of the hand that holds it.
