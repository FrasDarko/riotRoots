# Model D

`sections.json` combines the original Model D sections with `measurementsCm` for the fitted silhouette. The [bipedShell generator](../../../../../prkosEngine/procgen/bipedShell/)
fits its sections at load time. Its fitted crest opens into nine blades. `crestFront` and `crestReach`
set the sweep in either direction. `chestDepth` shapes the vest and `seatDepth` rounds the shorts
into the legs. Use `--skin design-b` to select the previous player skin with the same bat.

## Default bind pose

The engine defines the body in `prkosEngine/motion/biped/src/body.cpp`. `biped::bindPose`
in `pose.cpp` evaluates it through `prkosEngine/motion/rig/src/pose.cpp`. Measurements below
use centimetres, rounded to two decimals. Local pivots are in the parent's bone frame
(+X forward, +Y up, +Z right). Global pivots are in the study's model axes relative to the
pelvis (+X left, +Y up, +Z forward). The generated mesh adds 91.8 cm in Y to place the
soles at zero. Length runs from the joint to its own end.

| V16 role or native helper | Engine bone | Parent | Local XYZ | Global XYZ | Length |
| --- | --- | --- | --- | --- | ---: |
| Pelvis | pelvis | - | 0.00, 0.00, 0.00 | 0.00, 0.00, 0.00 | 7.28 |
| Lumbar base | spine1 | pelvis | -2.00, 7.00, 0.00 | 0.00, 7.00, -2.00 | 10.40 |
| Thorax (waist) | spine2 | spine1 | 0.00, 10.40, 0.00 | 0.00, 17.40, -2.00 | 19.70 |
| Thorax (chest) | spine3 | spine2 | 0.00, 19.70, 0.00 | 0.00, 37.10, -2.00 | 21.80 |
| Neck | neck | spine3 | 0.00, 21.80, 0.00 | 0.00, 58.90, -2.00 | 9.22 |
| Head | head | neck | 2.00, 9.00, 0.00 | 0.00, 67.90, 0.00 | 15.30 |
| Right clavicle | clavicle_R | spine3 | 6.00, 10.80, 2.00 | -2.00, 47.90, 4.00 | 14.47 |
| NearUpperArm | upperarm_R | clavicle_R | -5.00, 1.50, 13.50 | -15.50, 49.40, -1.00 | 27.70 |
| NearForearm | forearm_R | upperarm_R | 0.00, -27.70, 0.00 | -35.09, 29.81, -1.00 | 26.70 |
| NearHand | hand_R | forearm_R | 0.00, -26.70, 0.00 | -53.97, 10.93, -1.00 | 7.90 |
| NearThigh | thigh_R | pelvis | 0.00, 0.00, 8.70 | -8.70, 0.00, 0.00 | 43.70 |
| NearShin | shank_R | thigh_R | 0.00, -43.70, 0.00 | -8.70, -43.70, 0.00 | 41.40 |
| NearFoot | foot_R | shank_R | 0.00, -41.40, 0.00 | -8.70, -85.10, 0.00 | 13.26 |
| Right toes | toes_R | foot_R | 12.40, -4.70, 0.00 | -8.70, -89.80, 12.40 | 7.96 |
| Left clavicle | clavicle_L | spine3 | 6.00, 10.80, -2.00 | 2.00, 47.90, 4.00 | 14.47 |
| FarUpperArm | upperarm_L | clavicle_L | -5.00, 1.50, -13.50 | 15.50, 49.40, -1.00 | 27.70 |
| FarForearm | forearm_L | upperarm_L | 0.00, -27.70, 0.00 | 35.09, 29.81, -1.00 | 26.70 |
| FarHand | hand_L | forearm_L | 0.00, -26.70, 0.00 | 53.97, 10.93, -1.00 | 7.90 |
| FarThigh | thigh_L | pelvis | 0.00, 0.00, -8.70 | 8.70, 0.00, 0.00 | 43.70 |
| FarShin | shank_L | thigh_L | 0.00, -43.70, 0.00 | 8.70, -43.70, 0.00 | 41.40 |
| FarFoot | foot_L | shank_L | 0.00, -41.40, 0.00 | 8.70, -85.10, 0.00 | 13.26 |
| Left toes | toes_L | foot_L | 12.40, -4.70, 0.00 | 8.70, -89.80, 12.40 | 7.96 |

Near means anatomical right when walking towards +X. The rig rotates through a turn.
The patch stays on the left. The bat uses `hand_R` at local (1, −7, −2.5), global
(−57.15, 4.22, 0). The optional bottle uses `hand_L` at local (1, −7, 2.5), global
(57.15, 4.22, 0). Their native lengths are 84 and 30 cm, with grip offsets of 12 and
23 cm. V16 grip helpers span 80 and 24 pixels. The game equips only the bat.

## Fitting differences

- V16 uses 180 pixels per metre, with Y down in the recordings. The straight chain from ankle
  to HeadTip spans 321 px, already longer than the declared 315 px stature. The 383 px
  outside height includes the crest and boots. The engine's 175 cm goes from sole to
  the end of `head`, which serves as HeadTip. There is no separate tip bone.
- The V16 lumbar, thorax, neck and head spans are 37, 49, 12 and 20 px. Native spine
  joints share the trunk bend. The clavicles locate the shoulders 31 cm apart. The hip
  spacing is 17.4 cm. The 2D offsets and the static file's extra 49 px shoulder discrepancy
  never enter the 3D bind pose. The arms open from the study's 15° to the rig's 45°.
- V16 upper arm, forearm and hand lengths are 54, 46 and 9 px. Thigh, shin and foot
  lengths are 103, 100 and 24 px. Each section fits its own segment. At Y = −91.8 cm
  the heel, ball and toe tip are at Z = −6, 12.4 and 20.3 cm on both sides. The boot
  bends at the ankle and toe joints without moving the gameplay root.

## From motion to drawing

`seedAndSprocket/play/batter.hpp` exposes the solved global pose through `drawnPose()`
after the animation layers and IK. `stage/cast.cpp` and `stage/wardrobe.cpp` supply the
level origin and interpolated depth. World X points right, Y down and Z away from the
camera, with 25 game units per metre. The pose origin follows the pelvis.
`prkosEngine/character/src/bipedSkin.cpp` and `skinBinding.cpp` convert those global
frames into a palette. Each entry applies the pose relative to its origin times the inverse
bind once. The model vertex shader consumes that palette directly.
