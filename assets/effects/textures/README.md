# Effect textures — placeholders

**Every picture in this folder is a placeholder.** They were drawn by a small script so that
MichelsonMorley and Aether have atlases with real grids, padding and maps to work with. The final art will
be generated later: the project owner will hand generation instructions to Codex. Until then, judge timing,
grids, anchors and maps with these, never the look.

Each PNG says so in its text chunk (`Description: MichelsonMorley placeholder: ...`).

| File | Grid | Cell | Frames | Stored as | Used by |
| --- | --- | --- | --- | --- | --- |
| `fireball.png` | 4 × 2, read by rows | 128 px, 2 px padding | 8 (0–7) | sRGB, straight alpha | `effects/furnace-burst.json`, emitter `fireball` |
| `fireball-emission.png` | 4 × 2 (same grid, half the pixels) | 64 px | 8 | linear luminance mask | emission map of `fireball` |
| `smoke.png` | 4 × 2, read by rows | 128 px, 2 px padding | 8 | sRGB, straight alpha | `furnace-burst`, emitter `smoke` (its alpha fills the medium) |
| `spark.png` | 1 × 1 | 32 px | 1 | sRGB, straight alpha | `furnace-burst`, `spark-burst` (additive) |

## What the generated replacements must keep

The effects refer to these files by path and grid, so a replacement keeps, per file:

- the same name, grid (columns × rows), reading order (rows), number of valid frames and padding;
- sRGB colour with straight (not premultiplied) alpha; maps (`*-emission.png`, density, occlusion) are
  linear single-channel data stored in RGB, the same grid, any pixel size whose width and height divide by
  the grid;
- the subject centred on the cell's anchor (0.5, 0.5) in every frame, nothing touching the padding, and
  transparent pixels outside the subject (no matte colour);
- for flipbooks: frame 0 is the first moment (the fireball starts small and hot, grows and cools to dark red
  by frame 7; the smoke starts small and dense and grows, thinner, until frame 7);
- glow belongs in the emission map, not baked as a bright halo into the colour (bloom is added later, once).

Format details: [`prkosEngine/aether/EFFECTS.md`](../../../prkosEngine/aether/EFFECTS.md), section
`textures[]`.
