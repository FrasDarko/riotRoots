# Ceramic

The fine surface of the material buildings are cast from (`prkos/procgen/buildings/material.hpp`): one
repeating tile for all palettes and all buildings. The large patches of colour are not here: the engine
computes them in space.

| File | What it is |
| --- | --- |
| `manifest.json` | what one repeat covers, how high the relief is and how strong the tone, and where the maps are |
| `tone.png` | 512 × 512, 8-bit greyscale, linear: 128 leaves the pigment as it is, 1 and 255 take it `toneShare` darker and lighter |
| `height.png` | 512 × 512, 8-bit greyscale, linear: 128 is the plain surface, 1 and 255 lie `reliefM` below and above it |
| `chips.png`, `scratches.png` | 256 × 256, 8-bit greyscale, linear: the growth of the wear. A texel chips or is scratched once its growth exceeds one less the amount of wear |

The tone and the height show the same surface texel for texel and repeat in both directions, and so do the slopes across
their edges. There is no normal map: the renderer derives the slopes from the height
(`prkosEngine/render/src/ceramicTile.cpp`). The growth fields were made for an earlier material pack; no tool
here regenerates them.

Run `python3 tools/generateCeramicTile.py` from the checkout to regenerate the tone and the height with seed 7301.
They share periodic mineral and grain fields and groups of shallow pores. The grain contributes more to
tone at fine scales. Add `--preview /tmp/ceramic` for repeated tiles, details and two lighting studies.
`ctest --preset release -R engine.render.ceramic-tile` checks the maps against these rules.
