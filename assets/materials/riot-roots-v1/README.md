# RIOT ROOTS Foundry — Material Pack V1

60 materials at 400 px per world metre. Each colourway has its own painted albedo. Paint strata, chips and patina are already in the colour texture. The 17 priority-one materials cover palette A.

## Sampling

Use the physical extents and paths in `manifest.json`. All maps in a set share UVs. For planar mapping, U runs right and image rows run down. On top faces, V runs into depth. Tile surfaces in both axes and strips along U only. Keep sprites centered and sample them with clamped UVs.

| Map | Encoding and use |
| --- | --- |
| Albedo | 8-bit sRGB colour. Surfaces and strips use RGB. Sprites use straight RGBA with coverage in alpha. |
| Normal | Linear RGB, OpenGL tangent space. Red points right, green points up the image, blue points toward the viewer. Flat is (128, 128, 255). |
| Height | Linear grayscale. Black is low and white is high. The manifest gives the relief depth in metres. |
| Roughness | Linear grayscale from glossy (0) to matte (255). Engine fallback is 179. |
| Brass mask | Linear grayscale bare-metal coverage. Steel, iron, brass and copper can all contribute. Paint and non-metals use zero. Engine fallback is zero. |
| Transmission | Linear grayscale for glass only. High values transmit more exterior light. Mineral deposits transmit less. |

## Inventory

The asset ID is `<family>-<colourway>-a`. Rivets and the three connector families live in `sprite/`. The other families have their own directories.

| Family | Colourways |
| --- | --- |
| `enamel` | `petrol`, `turquoise`, `cobalt`, `mint`, `coral`, `ochre`, `violet`, `cream` |
| `cast` | `coral`, `red`, `cobalt`, `green`, `violet`, `dark-turquoise` |
| `ceramic` | `ivory`, `sand`, `light-blue`, `light-green`, `terracotta`, `muted-yellow` |
| `plaster` | `cream`, `sage`, `light-turquoise`, `grey-blue`, `light-violet`, `warm-sand` |
| `floor` | `cream-tile`, `sand-tile`, `terracotta-tile`, `teal-plate`, `composite` |
| `glass` | `light-blue`, `amber`, `milky`, `green`, `clear`, `smoky-violet` |
| `strip` | `brass`, `copper`, `bronze`, `steel` |
| `profile` | `ochre`, `violet`, `coral`, `turquoise` |
| `rivet` | `brass`, `dark-iron`, `ochre` |
| `plate-splice` | `ochre`, `bronze`, `coral`, `turquoise` |
| `plate-corner` | `ochre`, `bronze`, `coral`, `turquoise` |
| `plate-cap` | `ochre`, `bronze`, `coral`, `turquoise` |

## Previews and scope

`preview/overview.png` shows every albedo. Surfaces repeat twice on each axis, strips repeat twice along their length, and sprites appear on gray. The five palette sheets group the materials used together in the building presets.

All mandatory material maps are included. Optional recolouring masks and the optional spring sprite are omitted. Previews show albedo only. Appearance under Foundry's dynamic lighting has not been evaluated in-engine.
