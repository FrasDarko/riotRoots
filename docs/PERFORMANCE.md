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
   kept on the GPU beyond a memory ceiling.
5. **The frame loop does not allocate, read files, or wait for workers.**
6. **Shipping builds use link-time optimisation** (`cmake --preset shipping`).

## How to measure

Frame time of the game, without vertical sync, on a fixed number of frames:

```sh
build/release/bin/seed-and-sprocket [level.json] --frames 600
# frames=600 backend=vulkan first_ms=… median_ms=… p95_ms=… max_ms=…
```

`first_ms` is the time to the first complete frame (level load, generation, material upload);
`median_ms`, `p95_ms` and `max_ms` describe the frames after it. Report all four, with the machine
and the level, never an average FPS alone: a smooth median with a bad maximum is a stutter.

The game opens framing the whole level. To measure at the zoom a player sees, point the camera with
`--focus X Y WIDTH` (a world point and the width in metres the window shows: 16 m is the game's
default zoom, 80 pixels per metre in a 1280 pixel window):

```sh
build/release/bin/seed-and-sprocket assets/levels/examples/showcase.json --focus 22 42 16 --frames 600 --hidden
```

These are the CPU's times: the GPU works through a frame while the CPU prepares the next. What the
shadows cost the GPU, which waits for each frame, is printed by the shading test:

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
| a frame of Foundry with the GPU waited for, the same level, 1200 × 720 window, without and with the traces | 1.3 and 1.5 ms at 16 px/m, 1.9 and 2.1 ms at 58 px/m; on the GeForce RTX 5050 of the same machine 0.4 and 0.4 ms, 0.5 and 0.6 ms |
| shadows on the GPU, 1920 × 1080 (`engine.render.terrain-shading`) | sun 0.6 ms at 16 px/m, 0.8 ms at 64 px/m; with four lamps 0.8 and 1.1 ms; 0.15 ms without shadows; 114 144 triangles of buildings casting and taking them add 0.1 and 0.3 ms, with four lamps 0.2 and 0.5 ms (0.1 ms drawn without shadows) |

Frame cost does not grow with rock detail because the rock is painted once into tiles (rule 2).
The ~120 ms of full generation stays out of Foundry's frame loop: an edit shows a flat preview
silhouette at once and the full terrain is generated on a worker thread, then committed.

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
- The target hardware has not been measured yet. Before tuning anything further, run the two
  commands above on the weakest machine the game should support and record the result here.
