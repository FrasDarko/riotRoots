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
   or changing the selection regenerates nothing. An edit invalidates only what it touched.
4. **Only what is visible is drawn or uploaded.** Tiles outside the view are neither painted nor
   kept on the GPU beyond a memory ceiling.
5. **The frame loop does not allocate, read files, or wait for workers.**
6. **Shipping builds use link-time optimisation** (`cmake --preset shipping`).

## How to measure

Frame time of the game, without vertical sync, on a fixed number of frames:

```sh
build/release/bin/riot-roots --frames 600 [--level <file>]
# frames=600 backend=vulkan first_ms=… median_ms=… p95_ms=… max_ms=…
```

`first_ms` is the time to the first complete frame (level load, generation, material upload);
`median_ms`, `p95_ms` and `max_ms` describe the frames after it. Report all four, with the machine
and the level, never an average FPS alone: a smooth median with a bad maximum is a stutter.

Generation and painting cost, head-less:

```sh
ctest --preset release -R engine.terrain --verbose      # tests print their timings
```

Compare like with like: same preset (`release` or `shipping`), same level, same window size, and
run twice — the first run after a build also pays for cold file caches.

When a number gets worse, find out why before accepting it. Put the before/after numbers in the
commit message of every change that is meant to affect speed.

## Current numbers

Development machine: desktop GPU (Vulkan), `release` preset.

| What | Result |
| --- | --- |
| `riot-roots --frames 300`, level `examples/works.json` | level ready in 3.7 ms; median 0.42 ms, p95 < 1 ms per frame |

Terrain generation and painting are measured in the next section once per reference scene.

## Known costs and open items

- The architecture renderer issues one render pass per casting. It is cheap for today's levels;
  batching castings that share a material is the first thing to do when levels grow.
- The target hardware has not been measured yet. Before tuning anything further, run the two
  commands above on the weakest machine the game should support and record the result here.
