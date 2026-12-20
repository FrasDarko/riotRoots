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
| 07 | several areas of interest | done and checked |
| 08 | camera transition between characters, overview | done and checked |
| 09 | visibility, levels of detail, the windows' triangles | done and checked; no levels of detail, the generator unchanged |
| 10 | play does not depend on drawing | done and checked; a hit depends on the frame rate, as before |
| 11 | identity and lasting state | done and checked for what exists; nothing is saved or destroyed yet |
| 12 | vegetation, animation, effects, sound | done and checked for the characters; the rest written down for when it exists |
| 13 | quality that follows the load | done and checked; not tried on a GPU that cannot hold 60 |
| 14 | scenarios and hand-over | done and checked; no weaker GPU and no Windows machine were tried |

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
Windows builds. Without a limit: `--rock-memory 65536`; at most 256 MiB of it are made ahead.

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
on the same lattice; a lattice of another place or size rounds some texels another way (in that test 55 of 262144
channels, by up to 5 of 255; in the game more on the RTX 5050, see phase 14). Of the 14 reference pictures 10 are identical, 4 differ in 3 to 11 pixels by 1 of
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
- Open after this phase: zooming on the 780M, p99 about 35 ms. Phase 07 found what most of it was; the lattice,
  which has another resolution in every frame and is cast in full, is left for phase 08.

The view at (112 m, 20 m), 12 m wide, at 0.44 of the day and, for the light from the other side, at 0.06,
against the same picture with tiles prepared for twice the width and height at the same scale: before, up to 7
pixels differed, by up to 3 of 255; now none on either GPU.

Checks: `engine.sokrat.lightSteps` (two days in small turns, leaps, pauses, zoom), `engine.render.terrain-layer`
(every ray from the view passes over painted rock, for three directions; it fails with the level's own sun),
`engine.render.terrain-shading` (shadows that keep their direction cast nothing; no light, no rays). Without
steps the 14 reference pictures are as after phase 05; with steps up to 2.7 % of the pixels of the whole level's
picture differ from the even direction, by up to 20 of 255, and up to 0.2 % of the close evening view, by up to
30: shadow edges within the step. 267 tests; Windows builds. Leave out with `--without shadow-steps`.

## 07 — Several areas of interest

- `TerrainLayer::prepare` takes the places the view may go to next (`TerrainInterest`: a camera there, and how
  soon at the earliest). The game names where the camera is on its way to, the driven character while the free
  camera is elsewhere, and the character a change (Tab) would come to (`Game::lookElsewhere`).
- What they need joins the view's own list by place (`alsoWishes`): a tile both need is painted and held once,
  with the earlier time and the more important use of the two, and stays while either needs it.
- The view shown comes first, with all that is for it. A place elsewhere gets workers that have nothing else to
  do, at most half of them (a painting cannot be broken off), and at most `TerrainPolicy::elsewhereBytes` (64
  MiB) of what the view leaves of the limit. It gives way to everything but an earlier view's tiles. The place
  the camera is already on its way to counts as the view's own.
- Nothing was to be done for play itself: all characters are simulated once a frame whatever the view shows, in
  one world, so two areas never compute one twice, and walls do not matter to what is prepared.
- **The rock's textures are made while the level loads** (`TerrainPolicy::keptBytes`, in the game the whole
  limit). Found because this phase made zooming on the 780M slower (p99 33 to 41 ms): most of a long frame there
  was not casting shadows, as phase 06 supposed, but making textures, up to 38 ms in one frame. One costs 0.07
  ms while the level loads and 1 to 4 ms in play, and those of a wide view were released after it and made again
  for the next. The price: the rock takes 274 MiB all the time (with the resident 18), where it took 114 to 192
  at most. `--rock-memory M` lowers it.

The route `switch` plays the demo for 9 s with the batter at 112 m and the Crawler at 290 m and changes between
them at 3, 5, 7 and 7.3 s. For how long something stood in for detail after each change, ms, medians of three
runs, before (`--without elsewhere,kept-textures`) and after:

| Change | 780M | RTX 5050 |
| --- | --- | --- |
| 1, there for the first time | 959 → 602 | 933 → 599 |
| 2, back | 870 → 575 | 839 → 566 |
| 3 | 307 → 295 | 291 → 285 |
| 4, 0.3 s later | 708 → 561 | 824 → 557 |

What is left is about as long as the camera's flight over 178 m of rock: phase 08 takes it up.

p99 of the time between frames, ms, with the scatter of the three runs:

| Route | 780M | RTX 5050 |
| --- | --- | --- |
| fall44 | 11.6 (11.5–11.8) → 11.4 (11.2–11.6) | 10.9 (10.5–11.1) → 11.1 (10.6–12.6) |
| turn20 | 13.2 (12.5–13.7) → 13.3 (12.8–13.4) | 11.4 (11.4–11.6) → 11.5 (10.5–12.0) |
| zoom | 29.3 (29.2–32.3) → 26.3 (23.9–28.0) | 12.4 (11.7–13.0) → 11.6 (11.3–11.7) |
| switch | 17.8 (16.6–19.8) → 14.4 (13.4–15.2) | 12.0 (11.8–12.3) → 11.4 (10.6–12.1) |

- No holes in any run. Places elsewhere took at most 74 MiB on the led routes and 120 during a change, while the
  start is kept for the way back.
- With `--rock-memory 64` the changes take 437, 566, 302 and 553 ms on the 780M, of rock a level coarser.
- The zoom was measured again with the final code, the other routes before its last correction, which changes
  nothing where no texture was made in play. That earlier series had the zoom on the 780M at 32.2 → 20.5 ms, so
  how much is gained differs from series to series; its p95 is higher in both (14.1 → 16.0 and 14.3 → 15.8).
- The zoom is still above 16.7 ms: casting the whole lattice at a new resolution in every frame is what
  remains (phase 08).

Checks: `engine.render.terrain-demand` (wishes of two views), `engine.render.terrain-layer` (there and back with
no worker left to paint, half the workers at most, the same place asks for nothing, two views that pass by each
other without painting a tile twice, little room; no texture made in play with all of them kept, also when many
tiles are displaced at once), `game.play.controls` (who is next), `seed-and-sprocket.route.switch`. They fail when the
view does not come first, when a place elsewhere takes all workers, does not give way or is not kept, and when
the kept textures are ignored, miscounted or released together. 14 reference pictures unchanged bit for bit on
both GPUs; 269 tests; Windows builds. Leave out with `--without elsewhere` and `--without kept-textures`.

Risk: two characters are named at most, the next one only: with many of them a change to the one after it finds
coarse rock, as before.

## 08 — The camera's way to another character, and the overview

- **One movement out, across and in again** (`prkos::sokrat::ViewPath`, used by `FreeCamera::travelTo`): the
  place along the smooth step 6t⁵ − 15t⁴ + 10t³, the width in its logarithm, both at once. The view widens only
  as far as it takes to show where it comes from and where it goes, so two characters near each other need
  hardly any of it. It takes 0.3 s and 0.3 s more for each doubling of the width and each width crossed, at
  most 1.8 s. The place it goes to may move meanwhile (a falling character) without the way beginning anew; a
  change of mind goes on from the speed of place and width it has.
- **When a character takes commands** (`CommandGate`, `Session::handOver`): after Tab nobody does until the view
  is at most 2.5 times as wide as it will be and holds the new one (`--hand-over W`; **for a trial, the value is
  not decided**). It depends on the camera's simulated steps only, never on what is ready to be drawn, and is
  part of a recorded run. The press that changes the character starts nothing with either of them, a key held
  from before counts only once it is released, and the one left keeps its momentum and what it holds.
- **The way is known, so the rock along it is prepared** (`TerrainWaypoint`): at each step of the way at the
  resolution the view has there, and the place it ends at first of all that lies elsewhere.
- **Shadows while zooming** (`prkos::sokrat::ScaleSteps`, `Appearance::stepShadowScale`): their lattice keeps a
  resolution of a ladder instead of another one in every frame. At rest they are the same as without, bit for
  bit.
- **The lattice's textures** are made with an eighth to spare, per direction, and kept for 20 s: they were made 25
  times on the route `switch`, at 20 to 47 ms each, and now twice, once of it while the level loads.
- F shows the whole level from edge to edge, V goes back, both in the same movement.
- Nothing to do for layers with parallax or marks for characters far away: the game has neither.
- The day and all characters go on during a change.

p99 of the time between frames, ms, phase 07 → now, medians of three runs with their scatter:

| Route | 780M | RTX 5050 |
| --- | --- | --- |
| fall44 | 11.3 (11.1–12.1) → 11.3 (11.3–12.8) | 10.7 (10.7–11.4) → 11.1 (11.0–11.3) |
| turn20 | 12.7 (12.6–13.2) → 12.6 (12.1–12.9) | 11.3 (10.7–11.5) → 11.6 (10.8–11.6) |
| zoom | 30.9 (21.2–31.8) → 13.6 (13.4–14.1) | 11.6 (11.2–12.4) → 11.0 (10.6–11.7) |
| switch | 16.7 (16.2–16.8) → 14.3 (13.5–15.4) | 10.8 (10.5–11.0) → 11.6 (11.3–11.7) |
| overview, without this phase's parts → with | 12.7 (12.5–12.9) → 11.5 (11.2–11.8) | 10.6 (10.2–11.1) → 10.6 (10.5–10.7) |

For how long something stood in for detail after each of the four changes of the route `switch`, ms:

| Change | 780M | RTX 5050 |
| --- | --- | --- |
| 1, there for the first time | 604 → 389 | 600 → 289 |
| 2, back | 572 → 370 | 573 → 248 |
| 3 | 293 → 0 | 299 → 0 |
| 4, 0.3 s later | 563 → 0 | 557 → 0 |

- The zoom is below 16.7 ms at p99 on the 780M for the first time; one frame of it still takes up to 37 ms
  (median of the longest; 50 before). Depth cast on the way: 1.60 → 0.12 million texels a frame; rays 1.20 → 0.20.
- `turn20` on the 780M is from six more runs of each: three had given 12.5 and 14.3 ms, which did not hold.
- On the RTX 5050 a change costs 0.8 ms more at p99 than before: the view now shows 250 m of the level on the
  way, which it did not.
- Drawing needs more memory during a change: at most 209 MiB of targets instead of 144, of them the shadow
  lattice 202 instead of 137, for the wide view in the middle. The rock stays at its 274 MiB.
- No holes in any of the 72 runs.
- **Scales tried**: views from 8 m to 420 m across (the whole level) at 1280 × 720. The camera's zoom
  ends at 0.02, a view of 800 m; nothing wider than 420 m was measured. A world much larger than this one
  would need the tiles of its empty parts not to be listed one by one; at 380 × 80 m there is no need.

Checks: `engine.sokrat.viewPath`, `engine.sokrat.scaleSteps`, `engine.render.terrain-demand` (a known way),
`engine.render.terrain-shading` (while zooming, depth is cast in 2 of 48 frames, the picture lies nearer to that
of the screen's resolution than half of it does, and at rest it is the same), `game.camera.travel` (arrival
at a falling goal, near places, 41 changes of mind without a leap of speed, windows of five shapes, the whole level),
`game.play.handover`, `seed-and-sprocket.route.overview`. They fail when the gate forgets a key that was held,
lets a jump through late, never waits or is not recorded; when the way is late, too short, overshoots, forgets its
speed or never widens; when the steps swing, follow the last digit, never rest, are ignored or are coarser than
they say. 14 reference pictures unchanged bit for bit on both GPUs; 274 tests; Windows builds. Leave out with
`--without transition`, `way`, `shadow-scale`.

Risk: the numbers of the way (0.3 s a doubling, 1.8 s at most, 2.5 widths at the hand-over) are a first proposal,
to be tried in play.

## 09 — Visibility and levels of detail of the buildings

The buildings of a level are one list of triangles, drawn back to front without a depth test among themselves.
All of it was handed to the GPU in every pass: for the picture in every frame, wherever the view was, and again
for the shadows' depth and the material's skin where they were made anew.

- **Only the triangles near what is drawn** (`src/triangleRuns.hpp`, `Appearance::nearBuildings`): the list is cut
  into chunks of 512 consecutive triangles with a box round each, and a pass gets those whose boxes reach into
  what it draws, in their order, joined where they follow each other. What is left out would not have touched a
  pixel, so the picture is the same bit for bit. The picture, the shadows' depth and the skin each ask for their
  own part: a building beside the view still casts its shadow into it. Nothing is sorted and no building
  needs an entry of its own.
- Where no building is in the view, their pass is left out, and with it the depth of the rock they are drawn
  against.
- `RenderStats::buildings` tells apart the triangles there are and those handed over for the picture, the shadows'
  depth and the skin; the run report prints them with the draws.

A whole frame with the GPU's work at rest, ms, medians of three runs, all triangles → those near:

| Level, view | 780M | RTX 5050 |
| --- | --- | --- |
| set-in-rock-2, no building in the view, 8 m | 1.88 → 1.15 | 0.73 → 0.42 |
| set-in-rock-2, at the buildings, 12 m | 2.51 → 1.91 | 1.02 → 0.86 |
| set-in-rock-2, 40 m | 2.27 → 1.59 | 0.75 → 0.57 |
| set-in-rock-2, the whole level | 3.09 → 2.93 | 0.86 → 0.86 |
| windows, no building in the view, 8 m | 1.33 → 0.35 | 0.65 → 0.35 |
| windows, at the buildings, 12 m | 2.81 → 2.09 | 1.33 → 1.05 |
| windows, the whole level | 1.97 → 1.96 | 0.74 → 0.75 |

p99 of the time between frames, ms, phase 08 → now:

| Route | 780M | RTX 5050 |
| --- | --- | --- |
| fall44 | 11.1 (10.9–12.1) → 10.6 (10.4–10.8) | 11.5 (10.7–11.5) → 10.6 (10.4–11.4) |
| turn20 | 13.0 (12.8–13.3) → 10.9 (10.8–11.2) | 10.6 (10.3–10.9) → 10.7 (10.6–10.8) |
| zoom | 13.1 (13.0–13.3) → 11.1 (10.9–11.2) | 11.0 (10.6–11.7) → 10.8 (10.5–11.2) |
| switch | 13.8 (12.9–13.8) → 10.8 (10.7–10.9) | 11.2 (11.0–11.2) → 10.8 (10.5–11.5) |
| overview | 10.8 (10.5–10.9) → 10.6 (10.4–10.6) | 10.5 (10.4–10.6) → 10.5 (10.5–10.5) |

- Of the 508,775 triangles of set-in-rock-2 the picture now takes 0 a frame in fall44, 50 thousand in switch and
  160 thousand in zoom, which ends at the whole level.
- The whole level on the 780M is from eight runs of each in turn: both lie about 2.75 or about 3.1 ms.
- The longest frame did not change (zoom on the 780M 34–36 ms): it is not the triangles.
- Detail stands in for less time on the 780M, 678 → 100 ms in zoom and 714 → 0 in fall44: preparing the rock takes
  the processor half as long there (p99 5.6 → 3.1 ms), which shares its memory with the GPU.

**No levels of detail.** 508,775 triangles that touch no pixel cost the 780M 0.75 ms a frame, so a coarser mesh for
wide views could save at most that in a view that takes 3 of 16.7 ms, for a second mesh of 10 MiB and a change of
mesh that must not be seen. It becomes worth its price with several times as many triangles in one view.

**Where the windows' triangles come from** (`examples/windows.json`, 8 windows with 128 frames and 142 openings;
every triangle counted once, the sum is that of the mesh):

| Part | Triangles |
| --- | --- |
| ribs of the panoramas and the edges they share | 78,446 |
| the frames' inner edges, rounded in 3 steps | 49,446 |
| flat faces of the frames, bottoms of the vents | 37,586 |
| grooves round the frames | 20,044 |
| sills and reveals | 9,906 |
| the rear walls round them | 22,882 |
| everything else of the four buildings | 110,465 |
| **the mesh** | **328,775** |
| added where traces of the rock lie on it | 281,630 |
| **drawn** | **610,405** |

- The earlier pair of 283,993 and 114,841 triangles is two variants of a test scene and cannot be compared with
  this level.
- The windows' curves are not drawn too finely: between two of their points they are off by 0.36 mm in the median,
  1.0 mm at p95 and 3.0 mm at most. At the closest view (2 m across, 640 pixels per metre) that is 0.2, 0.6 and 1.9
  pixels, so no point can go without passing the 0.25 pixels that were set as the limit.
- None of their points is doubled or in line with its neighbours. 479 triangles have no area as drawn, 110 come
  twice: 0.2 % together.
- The front walls and roofs near the rock grow from 33,994 to 288,102 triangles, cut to 6 cm so that their
  corners can carry minerals and sediment; 60,043 of those added carry none. They are cut because a neighbour
  shares their edge, and leaving them whole would open cracks.
- So the generator stays as it is. **A job of its own for later**: laying the rock's traces on the buildings
  as a texture, as the rock has them, would take up to 281,630 triangles off this level. It is another way to draw
  them and needs its own comparison of pictures.

Checks: `engine.render.triangle-runs` (400 views against every single triangle), `engine.render.terrain-shading` (ten
views with and without rock, near against all: the same picture; nothing in view gives an empty one). They fail
when a chunk, a corner or an edge of the view is left out, when runs are not joined or kept from before, when the
shadows or the skin ask for another place, and when an empty view keeps the old picture. 14 reference pictures unchanged
bit for bit on both GPUs; 275 tests; Windows builds. Leave out with `--without near-buildings`.

## 10 — Play and its clocks

`Session::step` and `LevelArena` stay the only owners of play and collision. What was missing was the proof that
nothing of the drawing gets into them.

- **Play is the same however it is drawn.** `--play-log F` writes the fixed steps and a digest of the state of play
  (`play/playState.hpp`: every batter's body, swing and aim, every Crawler, every seed) after each frame.
  `tools/comparePlay.py` runs the demo, which has a clock of its own, as usual and in six other ways: half and a
  quarter of the detail, without lamps, with short days, without any of SOKRAT's parts, with 16 MiB for the rock,
  with the camera elsewhere. All 329 frames and 659 fixed steps are the same bit for bit. This is one program on
  one machine; nothing is claimed across processors or compilers.
- **Bodies go the same way at any frame rate**: the same commands on the same fixed steps at 30, 60 and 120
  frames a second give the same places and speeds of the batter and the Crawler, bit for bit.
- **A hit does not.** The bat and what it meets are worked out once a frame, as in the prototype, so a batted seed
  comes to rest 0.4 m elsewhere at 60 frames a second than at 120, and 2.9 m at 30. That is a rule of play and was
  left alone; working the strike out in the fixed steps would end it, and is the owner's decision.
- All characters and seeds are simulated once a frame whatever the view shows. One who is not driven goes on with the
  momentum it has (`game.play.players`, `game.play.handover`). There are no ropes, machines or bodies that rest, so
  nothing is simulated at another rate or worked out analytically.
- The collision of the whole level (9.06 MiB for set-in-rock-2, 45 ms) is there before play begins and knows
  nothing of the rock's tiles: late detail is never a missing floor. Loading it in parts is not needed at this
  size.

The clocks, which go apart in a long frame:

| Clock | Follows | In a frame at most |
| --- | --- | --- |
| play (characters, seeds) | the time between frames, in steps of 1/120 s; what is left over carries on | 0.05 s (`Session::longestFrame`), the rest is lost |
| camera, its way, the hand-over | the same time, in steps of 1/120 s | 0.25 s, the rest is lost |
| the day | the same time, evenly | 0.25 s |
| a bounded run (`--frames`, `--demo`) | 1/60 s a frame | |

That play stands during a stall rather than have a character move unseen comes from the prototype and is kept. After a
long frame the camera and the day are therefore up to 0.2 s further than play; nobody loses a command by it, as the
hand-over waits for the camera. A pause plays nothing, and play goes on from it as if there had been none. The run
report now prints the three clocks and the frames too long for play: in `switch` 8.9 s of wall clock, 9.0 of the
camera and 8.9 of play, with one such frame.

Nothing changed in what a frame does, so nothing was measured again.

Checks: `game.play.pace` (three frame rates, a frame of half a second, a pause, the digest),
`seed-and-sprocket.play-apart-from-drawing`. They fail when a long frame is made up for, when a pause plays, when a body
depends on the frame by a ten-millionth, and when the lamps or the free camera change the time that is played by as
little. 277 tests; 14 reference pictures unchanged; Windows builds.

## 11 — Identity and lasting state

The game changes nothing of a level while it runs: there is no destruction, growth or saving. So nothing was built
for them; what exists was tested, and what they will need is written down below.

Three kinds of data, kept apart since before this branch:

| What | Owner | Where it lives |
| --- | --- | --- |
| the authored level | `LevelDocument` | the file; decisions only |
| the state of play | `play::Session` | memory, gone when the game ends |
| all that is shown or collided with | terrain, buildings, traces, tiles, shadows | derived, may be dropped at any time |

- **Where a thing stands in the file says nothing about it.** Rooms, tunnels, platforms and openings listed the
  other way round give the same buildings, windows, supports, ways to walk, traces on the rock and the same drawn
  triangles, in another order.
- **A room moved about quickly** (within a block of the traces, over its border, into its neighbour so that the two
  buildings become one, taken out, put back), each time with what there was before, gives exactly what a level made
  afresh gives, and at the end exactly the first one. The rock is not generated again, and no block of traces is
  made again that is further than 6.8 m from every building that changed. Of a room that was taken out nothing
  stays: no rock taken, no way to walk, and its name is never given to another, also after saving.
- **Found and corrected:** the traces kept from an earlier result carried the number their building had in the list
  then. When buildings join or part, the numbers move, and a kept block held another number than one made afresh.
  Nothing read it, so no picture was wrong, but "the same bytes with any earlier result" was not true. The number is
  gone.
- **A picture of a place is the same before and after the view was elsewhere**: the 8 m at (290, 10) at the
  beginning of the route `overview` and after the whole level had been in view, on both GPUs, with 64 and with 274
  MiB for the rock: the same file in all four.

**The limit: the order of the curves in the file.** Curves whose rock may touch are generated together, and the
layout of the rock draws its random numbers by a curve's number in that group. Listing them the other way round
changes 0.2 to 1.3 % of the solid rock of the example levels. The layers and colours follow the curve's own
identifier; its shape does not. Nothing at runtime changes that order, so it is no danger to play; a level that is
edited by a tool must keep it. Drawing by identifier would change the rock of every existing level and is the
owner's decision.

What a change costs today, in milliseconds (one room moved by a metre; medians of three):

| | rock | buildings | traces | triangles for the GPU |
| --- | --- | --- | --- | --- |
| set-in-rock-2, the whole level | 1412 | 398 | 751 | 698 |
| after the change | 6, taken over | 352 | 265 | 701 |
| windows, the whole level | 91 | 307 | 512 | 696 |
| after the change | 0, taken over | 66 | 242 | 681 |

Local today: the rock by groups of curves, windows and the surfaces of supports by building, traces by blocks of 4
m. **Not local:** the triangles and what the buildings take of the rock (one list for the level, up to 35 MiB,
uploaded whole); the collision (45 ms, 9 MiB); the coarse rock (0.7 to 0.9 s, painted in the background); and any
point of a curve makes its whole group again, which in set-in-rock-2 is the whole level (1.4 s). Those are no more
than full rebuilds and are not called anything else. Something that breaks during play would need at least the
triangles and the collision in pieces; until a rule of play asks for it, nothing is done.

The order a change has to take, and what stands for each step today:

1. the bounds before and a revision: `Building::bounds`, `TerrainLayer`'s revision; at the end of a fixed step, in
   `Session`;
2. who belongs to whom: `prkos::castBuildings` from the changed document. SOKRAT does not decide when an island
   breaks;
3. the union of the bounds before and after: what the test compares; shadows need it swept along the sun;
4. the collision and the ways to walk first (`BuiltGround`, `LevelArena`), and what is drawn in the same frame;
5. then only what depends on it, with the earlier result as `previous`; a tile painted for an earlier revision is
   never shown (`engine.render.terrain-layer`, "terrains changed while tiles are painted");
6. saving, loading, out of view and back: what the tests of this phase do.

**Where saving would come in.** A save should hold differences from the level it came from, never anything derived:
the level (its path and a digest of the file), the file's version, and for each changed thing its identifier (`Id`;
a window by its room's identifier and its place there), the changed fields, and a mark for what was removed.
`Session` would be the owner, applied to a copy of `LevelDocument` before the game's `World` is made. Identifiers
are never given twice (`nextObjectId`), so a mark for something removed cannot meet something new. No format was
made for it.

Checks: `engine.runtime.identity-set-in-rock`, `engine.runtime.identity-windows`. They fail when a trace carries its
building's number, when a block looks only at itself and not around it, when kept blocks are made again, when a
wall's shape is drawn by the room's place in the list, and when a name is given again. 279 tests; 14 reference
pictures unchanged; Windows builds. Nothing changed in what a frame does, so frames were not measured again.

## 12 — Vegetation, animation, effects and sound

Of these the game has animated characters and a list of what happened in each step. There are no plants, particles,
fog or sound, and none were made for this phase.

**What exists, checked.** Every character is posed in `Session::step` from the time that is played, and
`stage::Cast::dress` reads only the session: neither knows of the view. The play log now also holds the events of
each frame and a digest of where every joint of every character stands, and `tools/comparePlay.py` compares them
too, with one more way of drawing: the camera in the sky, nobody in view. In all seven ways the 12 events come once
and in the same frames, and all 329 poses are the same bit for bit. So who comes back into view is where the motion
has got to, and nothing is posed or told anew. With a handful of characters nothing is animated at a lower rate; the
renderer already leaves out whom neither the view nor its shadows show.

**What the others will need**, and the check that is to run when they exist:

| System | What must be there | Stays the same at any quality | The check |
| --- | --- | --- | --- |
| plants | an identifier of their own or the owner's and a number in it; the stage of growth in the state of play; a seed from the identifier (`localSeed`) | the plant's place, parent, stage and silhouette; leaves are left out by a rank drawn once from the seed, so a thinner plant is part of the fuller one | the picture's outline at each level against the full plant's; a level kept, dropped and made again (as `engine.runtime.identity`) |
| plants that are climbed | root, bearings and what is solid in `Session`, never in a drawn level | what can be reached | `tools/comparePlay.py` with plants, at every quality |
| animation of secondary things | their phase from the time played, not from the frames drawn | the events of the motion | the same script: the column `poses` |
| particles, fog | an emitter tied to a place and an event; a mark for what tells the player something | danger, paths and the answer to a hit | the same events with the fewest particles; the marked emitters counted |
| sound | `PlayEvent` with its frame and order as the event's key; a place in the level; one listener that goes with the camera's way (`sokrat::ViewPath`) | which events are heard | two areas of interest that meet while something happens: heard once |

`PlayEvent` was made for sound and the interface, but two things are missing for it: an event has no key of its own
(its frame and place in the list would do), and events last until the next step, so a listener that skips a frame
loses them.

Checks: `seed-and-sprocket.play-apart-from-drawing`. It fails when characters out of view are not posed and when
events out of view are lost. 279 tests; 14 reference pictures unchanged; Windows builds. Nothing changed in what a
frame does.

## 13 — Quality that follows the load

Every lever was first tried by hand, at 1920 x 1080 (`--size`), whole frames with the GPU's work, the sun turning,
views at rest; medians of three runs on the 780M, milliseconds (median / p95):

| | 12 m of rock and buildings | 40 m | 12 m of windows |
| --- | --- | --- | --- |
| everything as it is | 5.0 / 9.4 | 3.3 / 5.1 | 5.0 / 8.7 |
| shadows cast again after 2 pixels, not 1 | 5.0 / 8.8 | 3.2 / 4.9 | 4.9 / 8.6 |
| **shadows at half the resolution** (`--shadow-detail half`) | 4.9 / **6.2** | 3.3 / 4.7 | 4.9 / **7.0** |
| **rock at half the resolution** (`--detail half`) | **3.2** / 7.1 | **1.7** / 2.9 | 4.3 / 7.9 |
| without lamps | 5.0 / 9.3 | 3.7 / 5.5 | 5.0 / 8.7 |
| without the steps of phase 06 | 9.0 / 11.0 | 5.9 / 7.5 | 8.4 / 10.5 |

So two things make a frame cheaper: coarser shadows take the peaks, coarser rock the ground they stand on. The
others were not made levers. Shadows at half the resolution change 2.9 % of the picture's pixels, 0.06 % by more
than 16 of 255.

- `sokrat::QualityGovernor` looks at the last two seconds. Frames are too slow when 95 of 100 do not stay within 1.1
  of the target in each quarter of them: one stall, or half a second of them, changes nothing. If the late frames
  are those with shadows cast, the shadows go down a step; if the others are late as well, the rock does. Two
  seconds later it compares: a step that made the frames faster by less than 5 % is taken back and not tried again
  for a minute, then two, four, up to fifteen.
- A setting is raised after five seconds in which the frames stay within 0.8 of the target, also counting what the
  step had saved. One that has to be lowered again within a minute waits twice as long the next time.
- `Quality` (the game) gives it its limits: the finest is what the player wants (`--detail`, `--shadow-detail`), the
  coarsest what the player allows (`--least-detail`, `--least-shadow-detail`), the target `--target-fps` (60). By
  default the shadows may go to half, **the rock is never made softer unless the player allows it**. Every change is
  logged with its reason, the old and the new value, what is expected and what came of it; the corner with the frame
  rate shows what is lowered.
- Nothing is changed while the camera is on its way to another character; nothing is counted while the window is
  minimised, play is paused or a frame took longer than 0.25 s. The wait for the frame limit is not part of a
  frame's time. The clock is the time that is played.
- A run of `--frames` keeps its quality unless it names a target, so pictures and measurements stay comparable.
  Fixed everywhere: `--without quality`.

What the specification lists and was not made a lever, and why:

| Strain | What answers it |
| --- | --- |
| the painting falls behind | nothing new: tiles are painted by when they are needed, places elsewhere get at most half of the workers and only what the view leaves (phases 03, 07) |
| uploads pile up | nothing new: they are limited by the time a frame has for them (phase 03) |
| geometry | there are no coarser buildings; they would save at most 0.75 ms (phase 09) |
| transparent effects | there are none |
| memory | at once, in `TerrainLayer`: coarser tiles, under a hard limit (phase 04) |
| not known | the quality stays |

Fixed quality → quality that follows the load, 780M at 1920 x 1080, medians of three runs of 1500 frames with the
GPU's work, the first seconds before the change among them:

| View at rest | Target, frames a second | median ms | p95 ms | p99 ms | Changes a run |
| --- | --- | --- | --- | --- | --- |
| 12 m of rock and buildings | 60 | 5.0 → 5.0 | 9.1 → 9.1 | 10.3 → 10.3 | 0 |
| 12 m of rock and buildings | 130 | 5.0 → 4.9 | **9.0 → 6.4** | 10.4 → 10.1 | 1: shadows to half |
| 12 m of windows | 130 | 5.0 → 4.9 | 8.5 → 8.3 | 9.6 → 8.8 | 1, 1 and 0: the frames lie on the limit of 8.5 |

On the routes `switch` and `turn20` at the target of 60, on both GPUs, nothing was changed in any of twelve runs and
the times of the frames are the same within their scatter (780M p99 13.2 → 12.2 and 11.9 → 12.1 ms, RTX 12.4 → 11.6
and 12.1 → 12.2). Neither was it in `switch` with a day of 20 s and a target of 130, which has the change of
character, the sun and the lamps at once: the GPU's 1.1 of the target are passed at no time for long enough.

Not known: whether these numbers are right for a machine that is really weaker. The 780M holds 60 frames a second at
1920 x 1080 without any of it, so what was tried is a target it cannot hold, not a GPU that cannot hold 60. A
compositor that makes the game wait for the screen would count as a slow frame; that is why 1.1 of the target are
allowed.

Checks: `engine.sokrat.quality` (simulated machines: accidents, a machine that just holds the target, shadows or the
picture too slow, a step in vain, ten minutes about the limit, pauses, a view on its way, fixed quality, eight
frames a second), `seed-and-sprocket.quality`, and play is the same while the quality falls
(`seed-and-sprocket.play-apart-from-drawing`). They fail when one moment is enough, when a step in vain is kept or
tried again at once, when a setting is raised without counting what it saved or without waiting longer each time,
when pauses or the camera's way are not heeded, and when shadows are lowered for a slow picture. 281 tests; 14
reference pictures unchanged; Windows builds.

## 14 — The scenarios and the hand-over

What shows each scenario of the specification. Tests run with every `ctest`; "by hand" was looked at or measured
once.

| | Scenario | What shows it |
| --- | --- | --- |
| S01 | a tile that is late | `engine.sokrat.coverage`, `engine.render.terrain-layer`: painters held back; a hole, a stand-in, an empty tile and an outdated one are counted apart |
| S02 | falling at 44 m/s | `seed-and-sprocket.route.fall44` fails at the first hole; table below |
| S03 | 20 m/s and back | `route.turn20`; the report's `seen_again`: what comes back is taken from what is kept, not painted again |
| S04 | zoom to the edge of the level and back | `route.zoom`, `route.overview`; by hand: the picture before and after the view was elsewhere is the same, bit for bit, on both GPUs |
| S05 | a view at rest, the sun still and moving | `engine.render.terrain-shading`, `engine.sokrat.lightSteps` |
| S06 | a whole day, low light, night, lamps | `seed-and-sprocket.shadows-through-a-day` (new, below) |
| S07 | characters far apart, a change of mind on the way | `game.play.handover`, `game.camera.travel`, `route.switch` |
| S08 | little memory, another level amid the work | `engine.render.texture-store`, `engine.render.terrain-layer` (40 changes of the level while tiles are painted) |
| S09 | the same play drawn in two ways | `seed-and-sprocket.play-apart-from-drawing` (eight ways) |
| S10 | windows, buildings, the rock's edge | the 14 reference pictures, `engine.render.triangle-runs`, `game.arena.*`: what stops a character is untouched by this branch |
| S11 | a change of shape across blocks | `engine.runtime.identity-*` |
| S12 | change of character, sun and lamps at once | by hand: `--route switch --day 20 --target-fps 130`, no change of quality in three runs; there are no other effects yet |

S06: `tools/compareDay.py` plays the demo to the low sun of the morning and of the evening, to the moon with the
lamps and to the time before sunrise, and compares shadows that were kept with shadows cast anew in every frame.
They differ in single pixels along shadows' edges, by up to 7 of 255 on the 780M and, 36 pixels of 640 x 360, by up
to 36 on the RTX 5050. The cause is the rounding of a lattice of another size: on the very same lattice both
pictures are the same, bit for bit, on both GPUs. The test allows 0.05 % of the pixels to be more than 8 apart. It
fails when the rays are kept though the light turned (3 to 7 %) and when what changed is not cast anew (up to 0.5
%); its camera hardly moves, so strips a move uncovers are left to `engine.render.terrain-shading`.

A reader who had not written it went through the whole change (`git diff main...HEAD`) and found nine mistakes in rare
states, none of which had shown in a picture or a measurement. All are corrected, and each has a test that fails without
its correction, but for the two marked, which are a line each in the game:

- A limit of many GiB (`--rock-memory 65536`) was taken as an order to fill the GPU with textures made ahead. At most
  256 MiB are made ahead now (no test), and a GPU that refuses one gets half of them back.
- With very little room for the rock, a view that suddenly got much wider could search for a coarser level for ever.
- Where the coarse rock is missing (a level of more than 32 tiles of 85 m) and the limit is reached, a wider view with
  the old one in it was never finished.
- In such a level the textures were not made ahead.
- The frames of the camera's way counted for the quality decided right after it. They no longer count at all.
- V after F went back to the character but showed the whole level's width; it shows what play had shown. F held down
  began its way again and again (no test).
- The speed of a place elsewhere was taken from its position in a list that a change of character reorders.
- A coarse tile that the view needs as its own could be painted twice.

The test for V found that the one for F, from phase 08, had framed a view of 2 m and not the level; it frames the
level now and holds.

The whole branch at 1920 x 1080: every part left out → every part in, medians of three runs. Time between frames in
ms, with the limit of 120 frames a second; "hole" and "late" are how long, of a route of 3 to 8 s, rock was missing
from the view and was not there in full detail (a stand-in counts as late):

| | p95 | p99 | longest | over 16.67 ms | hole, ms | late, ms |
| --- | --- | --- | --- | --- | --- | --- |
| **780M** fall44 | 12.6 → 9.7 | 19.8 → 10.8 | 66 → 40 | 1.7 → 0.2 % | 1559 → 0 | 1559 → 10 |
| turn20 | 24.0 → 10.3 | 57.3 → 12.0 | 141 → 46 | 25.9 → 0.1 % | 2244 → 0 | 2244 → 164 |
| zoom | 30.6 → 10.8 | 50.2 → 12.8 | 82 → 40 | 23.0 → 0.3 % | 1542 → 0 | 2472 → 2072 |
| switch | 21.4 → 10.4 | 46.2 → 12.4 | 184 → 52 | 10.5 → 0.2 % | 2519 → 0 | 2519 → 2205 |
| overview | 15.3 → 9.6 | 27.4 → 11.0 | 94 → 36 | 4.0 → 0.2 % | 1732 → 0 | 2816 → 648 |
| **RTX 5050** fall44 | 9.6 → 9.9 | 11.1 → 11.5 | 17 → 19 | 0.2 → 0.2 % | 1462 → 0 | 1462 → 0 |
| turn20 | 9.8 → 10.3 | 11.1 → 11.7 | 17 → 18 | 0.1 → 0.1 % | 435 → 0 | 435 → 131 |
| zoom | 10.6 → 10.1 | 12.8 → 11.6 | 23 → 20 | 0.2 → 0.2 % | 1287 → 0 | 2152 → 579 |
| switch | 9.8 → 10.0 | 12.2 → 12.2 | 20 → 18 | 0.2 → 0.1 % | 2224 → 0 | 2224 → 1880 |
| overview | 9.8 → 9.7 | 11.7 → 11.0 | 31 → 26 | 0.4 → 0.1 % | 562 → 0 | 1812 → 599 |
| **780M, 4 threads** fall44 | 9.6 → 11.4 | 11.7 → 12.9 | 39 → 41 | 0.2 → 0.2 % | 1710 → 0 | 1710 → 1393 |
| turn20 | 22.8 → 10.1 | 46.0 → 12.2 | 117 → 44 | 12.8 → 0.1 % | 3980 → 0 | 3980 → 1506 |

- The median is the limit of 8.3 ms everywhere after; before, up to 9.0 on the 780M. `switch` moves the camera in
  another way before and after (phase 08), so its rows compare what a player gets, not the same views.
- **What it costs**: the RTX 5050, which held 60 before, has 0.3 to 0.5 ms more at p95 in the two fast routes. With
  4 threads, falling takes 1.8 ms more at p95: there is now something to draw where there was a hole. The rock's
  textures are 274 MiB from the start instead of growing to 96 to 169; the process takes 40 to 350 MiB more.
- The quality was not changed in any of the runs.
- Measured before the corrections above. After them `turn20`, `zoom` and `switch` on the 780M and `switch` on the
  RTX 5050 are the same within their scatter (p99 11.5, 12.9, 12.9 and 11.8 ms, no holes).

What a player notices: never a hole in the rock; soft rock while the view zooms or goes to another character (0.25
to 0.6 s at a time, gone before it rests) and on four cores; one movement of the camera to the other character
instead of a cut, who answers when seen well; no stutter while the sun turns on the weaker GPU. What was not tried
is written in each phase; the main ones:

- **No weaker GPU and no Windows machine.** Four threads are not a weaker GPU. Windows builds in every phase and has
  not been run.
- 3840 x 2160, a screen of more than 120 Hz and a compositor that makes the game wait.
- Plants, particles, sound, saved games and destruction do not exist; phases 11 and 12 say what they will have to
  keep.

For the project's owner to decide, none of it needed for what is here:

- A hit depends on the frame rate, as before this branch (phase 10).
- The shape of the rock depends on the order in which a group's curves were drawn (phase 11).
- Whether the rock may be drawn softer when a machine cannot hold 60 (`--least-detail`, phase 13: no).
- When the next character takes commands (`--hand-over`, 2.5 widths) and how fast the camera travels (phase 08).

Leaving parts out: `--without` with `resident`, `foresight`, `interim`, `elsewhere`, `kept-textures` (the rock),
`shadow-depth`, `shadow-steps`, `shadow-scale` (shadows), `near-buildings`, `transition`, `way` (the camera),
`quality`. Foundry uses none of the game's choices and looks as it did.

## Going on

All phases of the specification are done. The owner asked which optimisation would help most now, for the analysis
only: nothing of it is begun.

- What is left to wait for is loading: 3.2 s for the level and 0.7 to 0.9 s for the coarse rock; a change in Foundry
  waits for much of the same code (phase 11). On the loading thread, `set-in-rock-2`: rock 1.38 s, buildings 0.39 s,
  the traces about 0.75 s on all threads, then `refineShell` 0.54 s on one, the painter's `prepare` 0.2 s.
- Single places in it: `refineShell` runs on one thread; `geometry::covers` goes through every edge of every ring
  (60 % of the buildings' time); `jsm::toInt32` takes 30 % of the rock's processor time, with an `fmod` also for
  numbers that already fit; `prepare` waits for the buildings without needing them. Together about 1 s, an estimate.
- The painter (28 ms a tile on one thread, 300 tiles a second on 15) has no such place. The GPU's share is within
  its time at 1920 x 1080; a weaker GPU or 3840 x 2160 would put the sun's shadows first (phase 13).
