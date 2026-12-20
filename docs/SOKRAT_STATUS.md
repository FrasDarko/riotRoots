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
| 01 | tell a hole, a stand-in and late detail apart | done and checked; DIA-03 (shadow texels) came with phase 05 |
| 02 | the whole rock kept coarsely, no holes | done and checked |
| 03 | paint by the time of need | done and checked; the 780M's frame times accepted with phase 05 |
| 04 | memory limits and replacing resources | done and checked |
| 05 | keep the shadows' depth when only the sun turns | done and checked |
| 06 | one direction for shadows and their casters, in steps | done and checked |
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

## 03 — Painting by the time of need

- `tileWishes` (`render/src/terrainDemand.hpp`) lists what a view needs: now, within 0.6 s as its edges move
  (each at its own measured speed, so falls, turns and zooms alike, at the level the view will then have),
  what can shadow it, and a tile's width round it. Casters are those whose shadow can reach the view, not
  those in the box round both as before.
- `sokrat::planWork` orders it for the workers there are: the coarse rock, then by the time of need; a caster
  gets one place in five while there are any; what would be ready only when its use is nearly over (less than
  0.1 s of it left) is left out. The queue is made anew every frame, so nothing in it is ever out of date.
- `TerrainPolicy::interim` (the game): where detail will be late by more than 1.5 paintings, a tile two levels
  coarser, holding sixteen of them, is painted first.
- What is foreseen takes at most half the texture budget.
- Uploads: what is in view first; one kept transfer buffer and textures that are filled again
  (`TextureStore`), 1.0 → 0.1 ms a tile on the RTX 5050 and 0.53 → 0.11 ms on the 780M in a probe of 200
  tiles. The budget's textures are made while loading.
- The workers copied a finished tile while holding the lock the drawing thread waits for. They no longer do:
  the longest preparation on the RTX 5050 went from 28 to 5.6 ms.

Detail late in view, ms (tiles of the view's own resolution missing), and only the coarsest rock there, ms:

| Route | RTX 5050, 15 workers | RTX 5050, 4 hardware threads | 780M, 15 workers |
| --- | --- | --- | --- |
| fall44 | 1466 → 0; 1444 → 0 | 1530 → 1408; 1513 → 1074 | 1533 → 1043; 1524 → 447 |
| turn20 | 375 → 33; 265 → 0 | 3615 → 1178; 3467 → 843 | 2443 → 79; 2221 → 6 |
| zoom | 1017 → 194; 144 → 0 | 2912 → 2683; 1471 → 1004 | 2431 → 1134; 1286 → 138 |

(Before: `--without foresight,interim`. After, RTX 5050: one run of the final order, the three runs before its
last changes gave 0, 92 and 257; four threads: two runs; 780M: three.)

- The limit: a tile of rock takes a worker 45 to 75 ms, so 15 workers paint 200 to 300 a second; with four
  hardware threads (3 workers) about 30. A fall at 44 m/s needs about 230 a second at the finest level. Four
  threads cannot give that, whatever the order.
- On the 780M the frames that are late are those in which the GPU casts the whole shadow lattice again because
  the sun moved; every call that hands it work then waits 8 to 20 ms. Its p99 got worse on turn20 (29 → 52 ms)
  and zoom (37 → 49 ms) with this phase; phase 05 took it to 18 and 37 ms.
- Memory: at most 201 MiB of tiles (turn20 178); the last complete view is kept only where the present one
  looks.

Checks: `engine.sokrat.foresight`, `engine.sokrat.workPlan`, `engine.render.terrain-demand` (against a plain walk
over time and space), `engine.render.terrain-layer`; 14 reference pictures unchanged bit for bit on both GPUs;
265 tests; Windows builds. Leave out with `--without foresight,interim`.

## 04 — Memory limits

- `TerrainMemory`: what the rock's textures are kept for (the view, ahead of it, standing in, resident, no use,
  released and kept to be filled again), the transfer buffer, and the painted tiles in the computer's memory.
  `RenderStats::shadowBytes` is the lattice's. The route report prints the most of each. Nothing is counted
  twice, also where the GPU shares the computer's memory.
- `TerrainPolicy::textureBytes` (96 MiB) stays a budget that a view may exceed. New is a hard limit,
  `TerrainPolicy::mostBytes`: 256 MiB in the game (`--rock-memory M`), none in Foundry. The resident rock (at
  most 32 MiB) comes on top of it.
- A tile has its place before it is painted: what is held and what is on its way counts. Room is made from what
  has no use, then from what is only foreseen, then from an earlier view's tiles, these only where the resident
  rock stands in. What is in view is never released for it.
- Where a view's own tiles do not fit it takes them a level coarser, now and ahead, and goes back once a fifth
  of the limit would stay free.
- A GPU that refuses a texture lowers the limit to what it had room for (until the next level or policy); the
  tiles held stay, the rest is tried again within it. Releasing is left to SDL, which waits for the frames that
  still read a texture; the device is never waited for.
- Another level, or the same one changed, while tiles are painted: late results of the earlier one are thrown
  away and its textures go back to be filled again.

Medians of three runs, p99 of the time between frames, ms, and the most rock textures, MiB (with the resident
18). "Before" is the binary of phase 06, run in turn with the others:

| Route | 780M: before, 256 MiB, 64 MiB | RTX 5050: before, 256 MiB, 64 MiB | Textures: before, 256 MiB, 64 MiB |
| --- | --- | --- | --- |
| fall44 | 12.2, 11.7, 10.8 | 10.6, 10.6, 10.2 | 119, 118, 82 |
| turn20 | 13.1, 13.1, 9.6 | 11.1, 11.3, 9.6 | 179, 177, 82 |
| zoom | 31.7, 32.4, 22.2 | 12.3, 12.2, 11.4 | 192, 194, 82 |

- No holes in any of the 54 runs. The default limit changes nothing on these routes: they need 177 to 194 MiB.
  With 64 MiB the rock is a level coarser in all of turn20, in 78 % of the frames of fall44 and 47 % of zoom,
  and detail of that level is late for at most 0.05 s in the first two.
- Found by the runs with 64 MiB: the tiles ahead of the view were still asked for at its full resolution. They
  took the room and were never seen (701 of 841 in turn20), and the coarse rock was in view for 4.6 of 5.9 s.
  Now `TileDemand::coarser` holds for both, and the test of the demand walks it.
- What several areas of interest would need at once, each 8 m wide and at rest: 24 MiB at (112 m, 20 m), 124
  MiB at (290 m, 20 m), and 5 MiB for an overview of the whole level; together 153 MiB besides the resident
  18. So a start, a destination and an overview fit into the limit, if what is foreseen gives way.
- These are estimates by the textures' formats. Read from the drivers during turn20, the process takes at most
  712 MiB on the RTX 5050 and 775 on the 780M (with 64 MiB: 548 and 644). Known parts: 128 to 141 before the
  level is loaded, rock 177 and 8, targets 144 (of them shadows 137), the materials' textures 110, meshes 31.
  The rest, 100 to 180 MiB, is what the drivers add: they take memory in blocks of 32 to 64 MiB.

Checks: `engine.render.texture-store` (a GPU that refuses, textures given back and filled again),
`engine.render.terrain-layer` (the record adds up; the limit holds in every frame and the view is covered; five
ways there and back leave the memory as it was; a GPU without room; 40 changes of the level while tiles are
painted), `engine.render.terrain-demand`. They fail without the reservation, without making room, and when the
tiles ahead forget the coarser level. 14 reference pictures unchanged bit for bit on both GPUs; 268 tests;
Windows builds. Without a limit: `--rock-memory 65536`.

Risk: the limit is for the rock alone. The shadows' lattice and the materials' textures are bounded by the
window's size and by the level's content, not by a limit of their own; phase 13 has to weigh them together.

## 05 — Keeping the shadows' depth

- The lattice's depth and its minima over 4 × 4 and 16 × 16 texels do not depend on the light. When only the
  light turns they stay, and only the rays and their softening are done again (`castShadows`). Before, every
  frame of a passing day cast all of it.
- While the light turns, the rays are cast over the view and not over the wider area kept for a light that
  stands still, since the next turn would undo it.
- The lattice stays where it lies while it holds what is needed and not over 1.6 times that; with a turning
  light it gets 64 texels to spare, and it shrinks only within what is kept.
- Cast in full as before: the first frame, textures made anew, another resolution, other depths.
- DIA-03: `RenderStats::shadows` says how many texels of depth and of rays were cast, how many were copied and
  why; the route report sums them up and lists them by frame.

Millions of texels a frame (depth, rays), and the time between frames on the 780M, p95 and p99, ms:

| Route | Depth | Rays | 780M, p95 | 780M, p99 | RTX 5050, p99 |
| --- | --- | --- | --- | --- | --- |
| fall44 | 5.08 → 0.08 | 1.89 → 0.94 | 12.2 → 10.0 | 31.4 → 14.5 | 11.8 → 10.8 |
| turn20 | 4.95 → 0.08 | 1.85 → 0.94 | 22.5 → 12.3 | 51.1 → 17.9 | 12.4 → 11.3 |
| zoom | 3.57 → 1.60 | 1.87 → 1.47 | 18.0 → 16.7 | 46.1 → 37.1 | 12.1 → 12.2 |

(Before: `--without shadow-depth`, in turn with the runs after.) The texels are counted work, not GPU time: SDL
gives no timestamps of passes. While zooming, the resolution of the lattice is another in every frame until it
reaches its finest, so all of it is cast again; that is what is left of the 780M's slow frames there.

Checks: `engine.render.terrain-shading` draws ten frames in which the light turns, the view moves and comes
closer and a building comes and goes, and compares each with one cast anew; it fails when the strips a move
uncovers are left out or the rays are kept though the light turned. Depth kept is exactly the depth cast anew
on the same lattice; a lattice that begins elsewhere rounds some texels another way (in that test 55 of 262144
channels, by up to 5 of 255). Of the 14 reference pictures 10 are identical, 4 differ in 3 to 11 pixels by 1 of
255. 266 tests; Windows builds. Leave out with `--without shadow-depth`.

## 06 — One direction for the sun's shadows, in steps

- TER-08 was still so: the tiles that cast shadows into the view were painted on the side of the level's own
  sun, while the lattice cast in the day's. The game now works out the ray once a frame (`Game::takeLight`,
  `prkos::paint::shadowRay`) and gives the same to `TerrainLayer::prepare` and to the renderer
  (`Appearance::shadowRay`). Foundry gives none and keeps the level's sun. The reach stays 200 units (8.33 m).
- `sokrat::LightSteps` keeps the direction the shadows are cast in until the shadow of something a metre
  nearer would lie a pixel (`--shadow-step P`) from its place, or the light has turned by 2°; then they take
  the light's direction of that moment. The light itself, its colour and the crawler's light go on evenly. A
  leap (another time, the moon after the sun) is one step, a pause none.
- While the light keeps turning, a moving view casts only the strips it uncovers.
- A sky whose direct light is 0 casts no rays; the depth stays for the lamps, and the rays are cast anew when
  the light comes back. In the game's day that is so only in the moment both bodies stand on the horizon, so it
  saves nothing there today.
- Lamps: one pass casts the shadows of all of them, a channel each, so they cannot be cast one by one and no
  saving is claimed. Which four of them light the frame no longer changes back and forth between two that are
  as far away (`Lanterns::keptM`); the carried one always comes first.

Without steps → with steps of 1 pixel, medians of three runs:

| Route | Rays, millions of texels a frame | 780M, p95 ms | 780M, p99 ms | RTX 5050, p99 ms |
| --- | --- | --- | --- | --- |
| still | 0.94 → 0.24 | 8.9 → 8.9 | 9.5 → 9.5 | 9.7 → 9.7 |
| fall44 | 0.94 → 0.27 | 10.4 → 10.1 | 13.4 → 11.8 | 10.5 → 10.6 |
| turn20 | 0.94 → 0.27 | 11.2 → 10.7 | 15.5 → 13.6 | 11.7 → 11.1 |
| zoom | 1.47 → 1.20 | 15.3 → 15.2 | 33.4 → 36.7 | 12.4 → 12.4 |

- What can be told from the scatter of the runs is the gain on the 780M in fall44 and turn20; the rest is the
  same within it (zoom on the 780M: 33.0 to 35.9 ms without, 28.7 to 37.2 ms with).
- A still view on the 780M with neither kept depth nor steps: p99 16.7 ms; with kept depth, with or without
  steps: 9.5 ms.
- In a day of 60 s the shadows of a view 8 m wide step 30 times a second, every 33 ms, by 1.3 pixels; the light
  turns by 0.3 pixels a frame. 0.5 pixels: every 17 ms, 0.47 million texels; 2 pixels: every 58 ms by 2.2, 0.14
  million. Their frame times do not differ from those of 1 pixel, which stays. A longer day steps less often.
- **Open:** zooming on the 780M, p99 about 35 ms: the lattice has another resolution in every frame and is cast
  in full. To be taken up with the camera's transitions in phase 08.

The view at (112 m, 20 m), 12 m wide, at 0.44 of the day and, for the light from the other side, at 0.06,
against the same picture with tiles prepared for twice the width and height at the same scale: before, up to 7
pixels differed, by up to 3 of 255; now none on either GPU.

Checks: `engine.sokrat.lightSteps` (two days in small turns, leaps, pauses, zoom), `engine.render.terrain-layer`
(every ray from the view passes over painted rock, for three directions; it fails with the level's own sun),
`engine.render.terrain-shading` (shadows that keep their direction cast nothing; no light, no rays). Without
steps the 14 reference pictures are as after phase 05; with steps up to 2.7 % of the pixels of the whole level's
picture differ from the even direction, by up to 20 of 255, and up to 0.2 % of the close evening view, by up to
30: shadow edges within the step. 267 tests; Windows builds. Leave out with `--without shadow-steps`.

## Going on

Next: phase 07 (several areas of interest), then 08, which also takes up the zoom on the 780M.
