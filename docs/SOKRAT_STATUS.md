# SOKRAT: progress

SOKRAT decides what of a level is prepared when, at what quality, and what is shown while it is late
(`prkosEngine/sokrat`, used by `prkos::render` and the game). This page is the record of its phases: what is
done, how it was checked, what is open and where to go on. Branch `sokrat`, from `main` ee48d3e.

Measured on a Ryzen 7 260 laptop with a GeForce RTX 5050 and the integrated Radeon 780M, release build,
1280 × 720, `examples/set-in-rock-2.json` (380 × 80 m), a day of 60 s, 15 worker threads, unless a line says
otherwise. Numbers are medians of three runs. What is estimated is called an estimate.

| Phase | What | State |
| --- | --- | --- |
| 00 | remove the earlier rooms and structures | done and checked (ee48d3e, before this branch) |
| 01 | tell a hole, a stand-in and late detail apart | done and checked; DIA-03 (shadow texels) comes with phase 05 |
| 02 | the whole rock kept coarsely, no holes | done and checked |
| 03 | paint by the time of need | next |
| 04 | memory limits and replacing resources | open |
| 05 | keep the shadows' depth when only the sun turns | open |
| 06 | one direction for shadows and their casters, in steps | open |
| 07 | several areas of interest | open |
| 08 | camera transition between characters, overview | open |
| 09 | visibility, levels of detail, the windows' triangles | open |
| 10 | play does not depend on drawing | open |
| 11 | identity and lasting state | open |
| 12 | vegetation, animation, effects, sound | open |
| 13 | quality that follows the load | open |
| 14 | scenarios and hand-over | open |

Decisions of the project's owner: work stays on the branch `sokrat`, which is pushed phase by phase and not
merged into `main` unasked; on a change of character no character takes commands until the new one is
readably in view.

Any part can be left out of a run to compare: `seed-and-sprocket --without NAME,...`.

## 01 — Diagnostics

- `TerrainLayerStats::coverage` (`TerrainCoverage`): the view in square pixels, split without overlap into
  detail, known to be empty, stand-ins (earlier, outdated, resident) and uncovered. Tiles asked for only for
  shadows or ahead of the view do not count. "Uncovered" is the area of tiles with nothing in their place,
  not a count of lost rock pixels.
- `TerrainLayer::pace` (`TilePace`): the life of each tile: asked for, painting, painted, uploaded, first
  seen. `spare` = first seen − ready; below zero it was late. Upload means handed to the GPU's queue: when
  the GPU has done it is not known and not claimed.
- `seed-and-sprocket --focus X Y W --route NAME [--report F.csv]`: a trip of the camera in real time that
  never waits for the rock; `--frames` keeps its meaning. The report counts every frame from the first one
  shown after loading. `--require-cover` makes a hole an error; no frame at all is one too.
- `reportTimings` also prints p99 and the share of frames over 16.67 ms.
- Not available: GPU time per pass. SDL's GPU interface has no timestamps; use a frame debugger
  (RenderDoc, Radeon GPU Profiler, Nsight) on a `--route` run, or `--sync` for the whole frame.

Checks: `engine.sokrat.coverage`, `engine.sokrat.samples`, `engine.render.terrain-layer` (a painter that holds
back or fails chosen tiles: hole without a stand-in, late detail with one, partly covered view, empty places,
the world's edge, another revision, failures, no room).

## 02 — The whole rock, coarsely

`TerrainPolicy::resident` (the game sets it, Foundry does not): once a terrain is shown, all of it is painted
at 6 pixels per metre (3 where that does not fit into 32 MiB; where neither does, the log says so and nothing is
promised) before anything else, and never released. A late tile's place is filled from the best tiles at hand,
cut to whole cells of the grid they share, each place once. Stand-ins cast no shadows; the last complete
view's tiles go on doing so. Play begins when the coarse rock is ready (at most 10 s later).

| Route | GPU | Frames with holes, ms: before → now | Coarse for, ms | p99 of the frames' spacing, ms |
| --- | --- | --- | --- | --- |
| fall44 | RTX 5050 | 164, 1403 → 0 | 1348 | 13.8 → 14.0 |
| fall44 | 780M | 164, 1532 → 0 | 1431 | 21.2 → 22.7 |
| turn20 | RTX 5050 | 16, 147 → 0 | 113 | 14.6 → 14.7 |
| turn20 | 780M | 244, 3220 → 0 | 3354 | 27.4 → 25.2 |
| zoom | RTX 5050 | 113, 959 → 0 | 1533 | 14.7 → 13.7 |
| zoom | 780M | 160, 1664 → 0 | 3560 | 25.5 → 34.9 |

- The zoom on the 780M takes about 3 ms more a frame at p95 (16.8 → 20.2): rock is lit where there was a hole.
- Coarse rock: 18 tiles, at most 18 MiB; 0.62–0.74 s of loading after the level itself (3.2 s).
- With all tiles ready the picture is the same bit for bit: 14 views on both GPUs against ee48d3e.
- Found on the way: what stood in from an earlier view could be released in the update that listed it
  (`map::at` during the zoom on the 780M); the test above now covers it.

Checks: `seed-and-sprocket.route.fall44`, `.turn20`, `.zoom` (with `--require-cover`).
Leave out with `--without resident`.

Risk: at 6 pixels per metre an edge is visibly stepped when the view is 8 m wide (160 pixels per metre);
phase 03 shortens the time it is seen.

## Going on

Next: phase 03.
