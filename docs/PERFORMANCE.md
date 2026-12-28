# Performance

The game has to be playable on weak hardware: an integrated GPU, four slow cores, 8 GB of memory.
This page says what that means for the code, how to measure, and what the numbers are today.

## Budget

| Work | When | Budget |
| --- | --- | --- |
| drawing a frame | every frame | 16.6 ms total at 60 Hz; engine CPU share ≤ 2 ms on the development machine |
| simulation step | 120 times a second | ≤ 1 ms |
| reacting to an edit in Foundry | per edit | preview ≤ 100 ms, full result in the background |
| loading a level | per level | ≤ 2 s to first playable frame; detail may arrive after it |

The development machine is far faster than the target, so the engine's share is kept small rather
than "just under 16 ms". Treat a number measured here as a lower bound.

## Rules that follow

1. **Nothing is generated while drawing.** Generators run when a level loads or changes; the frame
   loop draws prepared meshes and textures. The costs of the two are measured separately.
2. **Terrain is painted once, not shaded every frame.** Rock is rendered on the CPU into image
   tiles by worker threads (`procgen/terrainPaint`), uploaded as textures and drawn as a handful of
   quads. Frame cost is independent of how detailed the rock is, and an integrated GPU only blits.
3. **Tiles and meshes are cached and keyed by their inputs.** Moving the camera, resizing the window
   or changing the selection regenerates nothing. An edit invalidates only what it touched: a
   level's rock is generated in pieces (`prkos::TerrainPiece`), and only the pieces an edit reaches
   are generated again, side by side on worker threads.
4. **Only what is visible is drawn or uploaded.** Tiles outside the view are neither painted nor
   kept on the GPU beyond a memory ceiling. The game keeps one coarse copy of the whole rock besides
   (`TerrainPolicy::resident`, at most 32 MiB), so that a late tile is never a hole. All other tiles of
   the game's rock take at most 256 MiB (`--rock-memory M`); a view that needs more is shown coarser.
5. **The frame loop does not allocate, read files, or wait for workers.**
6. **Shipping builds use link-time optimisation** (`cmake --preset shipping`).

## How to measure

Frame time of the game, without vertical sync, on a fixed number of frames:

```sh
build/release/bin/seed-and-sprocket [level.json] --frames 600
# frames=600 backend=vulkan first_ms=… median_ms=… p95_ms=… p99_ms=… max_ms=… over_target=…
```

`first_ms` is the time to the first complete frame (level load, generation, material upload);
`median_ms`, `p95_ms`, `p99_ms` and `max_ms` describe the frames after it, and `over_target` is the share
that took longer than 16.67 ms. Report them all, with the machine
and the level, never an average FPS alone: a smooth median with a bad maximum is a stutter.

The game opens framing the whole level. To measure at the zoom a player sees, point the camera with
`--focus X Y WIDTH` (a world point and the width in metres the window shows: 16 m is the game's
default zoom, 80 pixels per metre in a 1280 pixel window):

```sh
build/release/bin/seed-and-sprocket assets/levels/examples/showcase.json --focus 22 42 16 --frames 600 --hidden
```

These are the CPU's times: the GPU works through a frame while the CPU prepares the next. With a
hidden window nothing holds the CPU back, so when the GPU is the slower one its work piles up unseen
(the run then takes far longer than its frames add up to). `--sync` waits for the GPU at the end of
every frame, so the times hold its work; measure the GPU's cost with it:

```sh
build/release/bin/seed-and-sprocket --demo --frames 300 --hidden --sync
```

`--frames` holds play back until a frame's rock is painted, so it cannot show what a fast view looks like.
`--route` does: it leads the camera along a fixed way in real time (`seedAndSprocket/director/route.hpp`), waits for
nothing and prints how long frames took, how much of the view was a hole or a coarse stand-in and how late
the tiles were (`--report` writes every frame to a file):

```sh
build/release/bin/seed-and-sprocket assets/levels/examples/set-in-rock-2.json --focus 290 -50 8 --route fall44 --hidden
```

What the shadows cost the GPU is also printed by the shading test:

```sh
ctest --test-dir build/release -R terrain-shading --verbose | grep "px per metre"
```

Generation and painting cost, head-less:

```sh
ctest --preset release -R engine.terrain --verbose      # tests print their timings
```

Compare like with like: same preset (`release` or `shipping`), same level, same window size, and
run twice — the first run after a build also pays for cold file caches.

When a number gets worse, find out why before accepting it. Put the before/after numbers in the
commit message of every change that is meant to affect speed.

## Current numbers

Development machine: AMD Ryzen 7 260 (8 cores, 16 threads) with its integrated Radeon 780M,
`release` preset, December 2026.

| What | Result |
| --- | --- |
| `seed-and-sprocket --frames 300`, level `examples/works.json` | level ready in 3.9 ms; first frame 0.09 ms, median 0.02 ms, p95 0.10 ms, max 2.2 ms |
| `seed-and-sprocket --frames 300`, level `examples/rock-gallery.json` (75 × 25 m of rock) | terrain 120 ms (layout 17, description 103); first frame 0.30 ms, median 0.01 ms, p95 0.01 ms, max 0.53 ms |
| terrain generation, full detail, reference scenes (`engine.terrain.pipeline`) | 40–195 ms per scene, layout included; 290 ms for the widest test world |
| terrain generation, preview detail | 40–90 ms per scene, layout included; 150 ms for the widest test world |
| terrain painting, one 512 × 512 px tile (`engine.terrain.paint`) | 47 ms on one thread; 9 ms per tile with 16 workers |
| peeled rock of the OchreV1 look, test world of 100 × 60 m (median of the seeds 0–9) | 52 ms once per terrain on a worker thread, next to 258 ms of generation, and 2.5 MiB; none after a change of palette or light. A 512 × 512 px surface tile 132 instead of 124 ms on one thread, at 24 and at 58.5 px/m. Nothing per frame: no texture, pass or draw call more |
| `seed-and-sprocket examples/showcase.json --focus 22 42 16 --frames 600` (80 px/m in 1280 × 720, Full detail) | start to finished picture 2.2 s, 850 MB peak; first frame 11.6 ms, median 0.38 ms, p95 2.3 ms, max 15.4 ms |
| the same, 20.5 m across (62 px/m) | 2.1 s, 760 MB; first frame 7.1 ms, median 0.34 ms, p95 2.3 ms, max 7.1 ms |
| the same, Half detail | 2.0 s, 670 MB; median 0.38–0.44 ms, p95 2.2 ms, max 6–9 ms |
| buildings set into the rock, `examples/set-in-rock.json` (2 rooms, 2 tunnels, 1 platform) | generation 18 ms with the supports solved, 12 ms reusing them (15 and 9.5 ms before the tunnels' joints were merged and the contact limited to where the rock lies against the edge); cut field 10.2 ms (569 × 306 texels; 7.6 ms before); building surface 6.2 ms (101 871 vertices) |
| traces where buildings meet the rock, `examples/set-in-rock.json` (77 m of joints, 41 blocks of 4 × 4 m) | on a worker thread: 222 ms whole (1.57 s on one thread), 115 ms after an edit of one room (20 blocks), 8 ms when nothing near a building changed; 87 ms to cut the buildings' surface finer (34 602 to 98 599 triangles). 7.3 MiB of maps and 26 395 triangles on the rock, painted into its tiles; the finished picture comes 0.1–0.2 s later, at 120–180 MB more at the peak. Nothing per frame |
| windows, `examples/windows.json` (8 windows of six kinds, 127 frames, in 5 rooms and a tunnel) | casting the buildings 340 ms whole, 34 ms without their windows, 58 ms when no window changes and 65–164 ms when one does. Surface 108 ms and 326 123 triangles, 40 ms and 114 841 without windows. Nothing per frame: a window is cast again only when something near it changes |
| lamps cast into rooms (`procgen/lightFixtures`), one building of 25 rooms with 0, 1, 10 and 50 lamps of one to three balloons | casting them 0, 6, 100 and 510 ms on one thread, once at loading; 0.5 ms for each that did not change after an edit. About 10 000 triangles a lamp. The building's surface 92, 95, 125 and 277 ms. The game's peak 199, 200, 228 and 402 MB. A frame of `--frames 200 --hidden --sync --day 0` on the integrated Radeon 780M at 80 px/m (median of eight runs' medians) 2.3, 2.9, 3.9 and 5.8 ms; with no lamp shining (`--no-lamps`) 2.0 and 2.4 ms with 0 and with 50, so nearly all of it is their light, four of them with shadows. The whole building in view (21 px/m) 3.1 and 4.1 ms. Nothing per frame, and no coarser shape for far lamps: at most 0.4 ms could be saved |
| the game on levels with buildings: `examples/set-in-rock.json` (99 223 triangles) and `examples/set-in-rock-2.json` (12 rooms, 3 tunnels, 3 platforms: 507 777) | preparing the buildings for drawing 0.35 and 1.4 s of the loading, level ready in 0.46 and 3.2 s. A frame of `--demo --frames 300 --hidden --sync` inside one, on the GeForce RTX 5050, against the same frame without the buildings drawn (median of three runs' medians): 1.0 → 1.5 and 0.9 → 1.6 ms in the level's own sun, 4.6 → 5.6 and 4.1 → 6.3 ms with the day passing and four lamps |
| a frame of Foundry with the GPU waited for, the same level, 1200 × 720 window, without and with the traces | 1.3 and 1.5 ms at 16 px/m, 1.9 and 2.1 ms at 58 px/m; on the GeForce RTX 5050 of the same machine 0.4 and 0.4 ms, 0.5 and 0.6 ms |
| shadows on the GPU, 1920 × 1080 (`engine.render.terrain-shading`, the median of three runs), the sun's kept while nothing changes | at 16 and at 64 px/m 0.21 and 0.25 ms with the sun's (0.6 and 0.8 ms when they were cast anew every frame), 0.50 and 0.51 ms with four lamps' too, 0.17 ms without shadows; with 119 328 triangles of buildings casting and taking them, in their material, 0.47 and 0.84 ms, with four lamps 0.75 and 1.27 ms, 0.41 and 0.75 ms without shadows |
| the buildings' material in that view (`buildingMaterial.glsl`: five noises and up to six reads of two 512 and 256 px tiles a pixel) against the plain colour it replaced | 0.17 and 0.53 ms of it at 16 and at 64 px/m; on the integrated Radeon 780M 1.8 → 2.4 ms and 1.2 → 2.3 ms with the shadows, 2.9 → 3.2 ms and 2.6 → 3.5 ms with four lamps. 1.6 MiB of tiles; a change of the material uploads nothing |
| the relief of that material's skin (`buildingSkin.frag`: three noises and two searches for the nearest cell borders a texel), kept in 17 MiB of texels fixed in the level | within the spread of the runs, 0.03 ms at most, while the view stays; worked out for every pixel of every frame it took 1.2 and 2.7 ms at 16 and at 64 px/m. A frame that uncovers a strip of 64 pixels of buildings 0.06 and 0.15 ms more, the whole view anew (an edit, a change of the material, half an octave of zoom) once 1.2 and 2.8 ms; on the integrated Radeon 780M 0.1 and 0.3 ms, 2.5 and 5.4 ms |

Frame cost does not grow with rock detail because the rock is painted once into tiles (rule 2).
The ~120 ms of full generation stays out of Foundry's frame loop: an edit shows a flat preview
silhouette at once and the full terrain is generated on a worker thread, then committed.

## Day, night and lamps on a weak GPU

Intel i7-7700K with a GeForce GT 710 (driver 456.71, Vulkan), `release` preset, December 2026. The game's
demo on `examples/rock-gallery.json`, 1280 × 720, Full detail, 300 frames with `--sync`; the median of two
runs (p95 in brackets, frames in ms). At the follow camera's zoom the shadow lattice holds 144 texels per
metre: 2240 × 2256 texels, of which the sun's rays start in 1664 × 1152, each up to 1200 texels long.

| Run | Median | p95 |
| --- | --- | --- |
| `--day 0 --no-lamps`: the level's own sun, as before | 9.3 | (16) |
| `--day 0`: four lamps (the carried one and three hung) | 30.0 | (41) |
| `--no-lamps`: the day passing | 45.6 | (64) |
| default: both | 66.4 | (87) |

Where it goes, found by leaving out one pass at a time (temporary switches, not in the code):

| Cost | ms |
| --- | --- |
| the sun's rays cast again (`shadowMarch.frag`, `shadowSoften.frag`) because the light turned since the last frame | 24 |
| the depth of the rock and the rooms cast again with them, which does not depend on the light at all | 9 |
| the lamps' rays (`lampMarch.frag`): one lamp; four lamps | 6.8; 9.5 |
| the lamps' light where the rock, the rooms and the models are drawn, four lamps (one: 3.5) | 6 |
| the models' capsule shadows in the sun; the four lamps' on top of them | 1.8; 4.4 |
| softening the lamps' shadows | < 0.5 |

`Appearance::shadowDetail` (not an option of the game yet) takes the lattice to half or a quarter of the
resolution in each direction: both features cost 27.6 ms at Half and 18 ms at Quarter (Half: 6.7 ms for the
level's own sun, 20 ms with the day passing, 15 ms with the lamps).

What to do about it, the most for the least first; the gains marked measured come from the switches above,
the others are estimates:

1. **Keep the depth when only the light turns.** Done (`Appearance::keepShadowDepth`,
   [SOKRAT_STATUS.md](SOKRAT_STATUS.md), phase 05): the depth is the same for any light, only the rays are
   cast again. On this GPU leaving the depth out had measured −9 ms with the day passing (45.6 → 36.9, both
   features 66.4 → 56.8); the finished change has not been measured on it.
2. **Move the sky's light in steps.** Done for the shadows alone (`prkos::sokrat::LightSteps`,
   [SOKRAT_STATUS.md](SOKRAT_STATUS.md), phase 06): the light turns evenly, its shadows follow once they would
   lie a pixel from their place. That casts about a quarter of the rays in a 60 s day and fewer in a longer
   one. Not measured on this GPU. Casting a step over several frames is left for when a single step is too
   slow.
3. **Cast the shadows at a lower resolution where the GPU is weak.** Half: 66 → 27.6 ms (measured), without
   any other change; softer edges. This is what the planned level-of-detail module should choose by the
   hardware; for now it could be a `--shadow-detail` option of the game.
4. **Cast the lamps' shadows at half the lattice's resolution, and only within each lamp's reach.** They are
   soft anyway, and one lamp alone costs 6.8 ms because the carried one reaches over most of the view:
   −5 ms or so of the 9.5.
5. **Give each rock tile only the lamps that reach it.** `terrain.frag` and the rooms loop over every lamp of
   the frame in every pixel, two layers of rock deep; most pixels are within reach of one lamp or none:
   about −4 of the 6 ms.
6. **Lay the lamps' model shadows only where they can fall** (within a lamp's reach around the models'
   boxes, as the sun's are laid over the boxes swept away from it), instead of over the whole view: about
   −3 of the 4.4 ms.
7. **Lamps without shadows.** Small decorative lamps (the hung lanterns) could skip theirs
   (`Lamp::shadows`): about 1 ms each in the rays, and their model shadows.

With 1 and 2 the day passing would cost a few ms over the still sun, and with 4 to 6 four lamps about
9 ms on this GPU: the default game at 20–25 ms a frame, and about 15 ms with 3 as well.

## Known costs and open items

- The architecture renderer issues one render pass per casting. It is cheap for today's levels;
  batching castings that share a material is the first thing to do when levels grow.
- Full terrain generation (~120 ms for a 75 × 25 m level) is above the 100 ms preview budget. It
  runs off the frame loop, so it costs latency, not frames; the description stage is where the
  time goes and the first place to look.
- Foundry makes the buildings' cut field (`buildings::cutField`) and their drawn surface on the
  editing thread when the buildings change, and reuses them otherwise. About 17 ms for the example
  above; it grows with the area the buildings cover. Moving it to a worker is the first step when
  levels with many buildings make dragging stutter.
- A lamp whose room is moved is cast again at every step of the drag, 6 to 20 ms for each lamp of that room:
  its plan is made at its place in the level (`CastLamp::key`). And every change of a building draws all of its
  lamps' surfaces anew, some 4 ms a lamp: dragging stutters in a building with dozens of them.
- The target hardware has not been chosen yet. A GeForce GT 710 is measured above: the shadow lattice
  is what costs on it — cast anew every frame while the day's light turns, and the lamps' rays over the
  whole view.
