# Protagonistica B · Batter
Character model made outside the engine (the project's "Protagonistica B", game version `Protagonistica-B-igra.glb`):
copper curls over shaved sides, denim vest with a carnation on the back, red armband, denim shorts, canvas boots.
120,740 triangles in 17 parts, 20 embedded PNG maps (base colour, normal, ORM; about 18 MiB decoded with mipmaps), one skin of 60 joints.
It stands in a relaxed A-like pose, not the engine's: `fitDirections` turns each limb onto the rig's bind pose.
`skin.json` maps:
- `bones`: the rig's 22 bones to the model's joints (`forearm_R` is `lowerarm_r`, `shank_R` is `calf_r`,
  `toes_R` is `ball_r`, `spine1` is `spine_01`, `neck` is `neck_01`; the rig's `_R`/`_L` are the model's `_r`/`_l`),
  the 30 finger joints (`index2_L` is `index_02_l`) and the crest joints: `crest1` `Hair.Crown`, `crest2` `Hair.Front`,
  `crest3` `Hair.Nape`. These three hang side by side under the head, not in a chain, so each sweeps about its own pivot.
- `hide`: `Boca.L*` (a bottle in the left hand) and `Palica.R*` (a bat in the right) are left out; the game's bat is
  an item of its own (`items.bat` is `design-b`). `Grip.L/R` and `Eye.L/R` have no bone and follow the hand and head.
- Vertex colours (the curls, the armband) are averaged into their material's base colour: the hair is one copper, not a gradient.
