# Effect textures

Furnace Burst uses a 16-frame blue plasma shell, a matching intensity map and an expanding pressure
front. The shell integrates a turbulent emissive volume along each viewing ray. Each spark or
fragment spins with one of eight shard silhouettes. Its own position history forms a fading
trail that follows its bounces. Separate rays stop at walls.
The older orange fireball, smoke and spark files are placeholders, identified in their PNG metadata.

| File | Grid | Cell | Frames | Stored as | Used by |
| --- | --- | --- | --- | --- | --- |
| `mushroom-cloud.png` | 8 × 8, read by rows | 256 px, 3 px padding | 64 | sRGB, straight alpha | `nuclear-burst`, emitter `cloud` |
| `plasma-shards.png` | 4 × 2, read by rows | 96 px, 2 px padding | 8 | sRGB, straight alpha | `furnace-burst`, emitters `sparks` and `debris` |
| `plasma.png` | 4 × 4, read by rows | 192 px, 3 px padding | 16 | sRGB, straight alpha | `furnace-burst`, emitter `fireball` |
| `plasma-emission.png` | 4 × 4 | 192 px, 3 px padding | 16 | linear luminance mask | plasma emission |
| `pressure-front.png` | 1 × 1 | 320 px | 1 | sRGB, straight alpha | `furnace-burst` and `nuclear-burst`, emitter `pressure-front` |
| `fireball.png` | 4 × 2, read by rows | 128 px, 2 px padding | 8 (0–7) | sRGB, straight alpha | original orange flame |
| `fireball-emission.png` | 4 × 2 (same grid, half the pixels) | 64 px | 8 | linear luminance mask | orange flame emission |
| `smoke.png` | 4 × 2, read by rows | 128 px, 2 px padding | 8 | sRGB, straight alpha | `furnace-burst` smoke and `nuclear-burst` billows |
| `spark.png` | 1 × 1 | 32 px | 1 | sRGB, straight alpha | `spark-burst`, `nuclear-burst`, `pollen-burst` (additive) |
| `shards.png` | 4 × 1 | 64 px, 2 px padding | 4 | sRGB, straight alpha | `pollen-burst` and `pollen-shards`, emitters `shards-*` (grey: the emitters colour it) |
| `pollen-orb.png` | 1 × 1 | 256 px | 1 | sRGB, straight alpha | `pollen-orb`, emitter `body` |

## What the generated replacements must keep

The effects refer to these files by path and grid, so a replacement keeps, per file:

- the same name, grid (columns × rows), reading order (rows), number of valid frames and padding;
- sRGB colour with straight (not premultiplied) alpha; maps (`*-emission.png`, density, occlusion) are
  linear single-channel data stored in RGB, the same grid, any pixel size whose width and height divide by
  the grid;
- the subject aligned to the emitter's anchor in every frame, nothing touching the padding, and
  transparent pixels outside the subject (no matte colour);
- for flipbooks: frame 0 is the first moment (the fireball starts small and hot, grows and cools to dark red
  by frame 7; the smoke starts small and dense and grows, thinner, until frame 7);
- glow belongs in the emission map, not baked as a bright halo into the colour (bloom is added later, once).

Format details: [`prkosEngine/aether/EFFECTS.md`](../../../prkosEngine/aether/EFFECTS.md), section
`textures[]`.
