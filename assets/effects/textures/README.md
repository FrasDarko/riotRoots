# Effect textures

Furnace Burst uses a 16-frame blue plasma shell, a matching intensity map and an expanding pressure
front. The shell integrates a turbulent emissive volume along each viewing ray. The bright centre
and trails are separate emitters. Moving particles generate the rays so they can stop at walls.
The older orange fireball, smoke and spark files are placeholders, identified in their PNG metadata.

| File | Grid | Cell | Frames | Stored as | Used by |
| --- | --- | --- | --- | --- | --- |
| `plasma.png` | 4 × 4, read by rows | 192 px, 3 px padding | 16 | sRGB, straight alpha | `furnace-burst`, emitter `fireball` |
| `plasma-emission.png` | 4 × 4 | 192 px, 3 px padding | 16 | linear luminance mask | plasma emission |
| `pressure-front.png` | 1 × 1 | 320 px | 1 | sRGB, straight alpha | `furnace-burst`, emitter `pressure-front` |
| `fireball.png` | 4 × 2, read by rows | 128 px, 2 px padding | 8 (0–7) | sRGB, straight alpha | original orange flame |
| `fireball-emission.png` | 4 × 2 (same grid, half the pixels) | 64 px | 8 | linear luminance mask | orange flame emission |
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
