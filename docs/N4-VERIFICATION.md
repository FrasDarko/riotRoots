# N4 production renderer and native Foundry interface

## Production renderer

Foundry and the future game share SDL3 GPU. Vulkan is the verified Linux driver. The isolated GL benchmark remains available for development comparisons. N3C measured the 1080p tower at 6.37 ms median with SDL GPU versus 8.14 ms with GL on this Intel adapter. [Decision and architecture](ARCHITECTURE.md) · [N3C data](N3C-VERIFICATION.md)

The production layout reorders paint batches only across disjoint bounds. Touching bounds remain ordered. The first parity triangles and steel quad remain available to the loading silhouette. Blocks of 160 original ranges bound the scheduling search. Cropped structures with at least 16,000 vertices use a render-only index of contiguous groups of at most 32 triangles, including every fan anchor. The viewport expansion is one drawable pixel. A fully visible assembly skips the index scan. Retained surface spans with the same material share one binding and parameter update. The shader, exact openings and rear/front order remain shared. Overdraw from genuinely overlapping surfaces still contributes to shading cost. The normal pass submits without a fence or pixel readback.

### Same-device regression and benchmark

Three independent Release processes per layout render the N3C scenes on Intel HD Graphics 5500, Mesa 23.2.1, SDL 3.4.2 and X11. Each steady row contains 300 warm samples. Both layouts run the same SDL implementation with the same source assets, camera, lights and targets. Frame time spans material submission, material fence, offscreen composition and final completion. Device execution time is unavailable through this SDL API. Nineteen RGBA pairs passed pixel-for-pixel checks, including a full bridge, four crops, seven inspection channels, opposite lighting, the silhouette and overlapping planes. The comparison covers 4,864,000 pixel positions. [Pixel checks](n4/pixel-checks.csv) · [Raw offscreen samples](n4/offscreen.csv.gz) · [All distributions](n4/scaling.csv)

| Warm scene | Source draws / vertices | Production draws / vertices | Source frame ms, median / p95 / p99 / max | Production frame ms, median / p95 / p99 / max |
|---|---:|---:|---|---|
| world1000 | 25 / 9378 | 25 / 9378 | 3.26 / 3.64 / 4.11 / 4.21 | 2.98 / 3.54 / 3.92 / 4.28 |
| moving16 | 400 / 150048 | 400 / 150048 | 5.99 / 8.78 / 9.29 / 9.45 | 7.25 / 8.83 / 9.40 / 9.67 |
| layers8 | 200 / 75024 | 200 / 75024 | 7.11 / 8.47 / 8.89 / 9.93 | 7.03 / 8.26 / 9.37 / 10.95 |
| tower | 136 / 54450 | 47 / 54450 | 3.04 / 3.69 / 4.71 / 5.38 | 2.88 / 3.44 / 5.12 / 5.98 |
| tower1080 | 136 / 54450 | 47 / 54450 | 5.86 / 8.58 / 9.66 / 11.12 | 5.59 / 7.80 / 8.53 / 9.30 |
| fullBridge | 86 / 39534 | 63 / 39534 | 2.77 / 3.50 / 3.90 / 5.39 | 2.88 / 3.28 / 3.62 / 4.13 |
| croppedBridge | 86 / 39534 | 45.5 / 12732 | 4.15 / 5.95 / 6.25 / 6.92 | 3.72 / 5.79 / 5.98 / 6.97 |

The production tower keeps all 54,450 vertices. On the whole bridge the spatial scan visits zero chunks. On a moving crop the workload falls to approximately one third of its original vertices. The pilot's 16 visible small A instances went from 6.00 to 7.22 ms median for only two fewer draws per assembly. The final policy keeps the source order below 32 paint batches. The resulting small-scene control has identical draws and vertices with both layouts. Variation between equally sized workloads reflects host and driver variance on one workstation. Distribution tails, shading and presentation remain relevant even when encoding becomes cheaper.

### Continuous window presentation and unique geometry

One visible 1920 × 1080 X11 window exercised 3,600 consecutive frames. The scene contains a connected 40 m bridge and 15 separately authored structures with distinct geometry, seeds derived from their identities, slopes and bearing coordinates. The initial total is 180,288 vertices. The view alternates between a complete-yard overview, travelling across the yard, and continuous cropped pan/zoom along the bridge. Directional light varies every frame. Every 90 frames a real edit transaction changes a bridge endpoint. The 40 edits each regenerated one of the 16 islands. Samples end at return from SDL_RenderPresent. The event loop processes window events. GPU work can overlap across normal frames. Every sixtieth frame is separately identified by a material fence for profiling. There is no portable device timer or physical scanout timestamp. CPU RSS uses Linux process high-water accounting. [Window samples](n4/window.csv.gz)

| Window interval | Samples | Median / p95 / p99 / max ms |
|---|---:|---|
| Steady navigation and lighting | 3559 | 9.11 / 14.94 / 17.51 / 31.69 |
| Present call during navigation | 3559 | 7.56 / 13.60 / 16.53 / 19.07 |
| Profiled host encoding | 60 | 0.47 / 2.83 / 4.10 / 4.10 |
| Profiled CPU submission | 60 | 0.17 / 0.46 / 0.58 / 0.58 |
| Profiled material-fence wait | 60 | 11.05 / 23.96 / 30.19 / 30.19 |
| Local edit transaction | 40 | 34.51 / 41.29 / 51.15 / 51.15 |
| Edited frame through present | 40 | 39.78 / 51.47 / 60.76 / 60.76 |

The first overview took 297.35 ms including synchronous loading of 21 material textures and 16 initial VBOs. The production editor keeps its asynchronous material worker. The slowest navigation frame was 31.69 ms, with 30.59 ms inside the painter and 1.10 ms in the present call. The 567 ms warm zoom event remains unexplained. A return from present may include driver backpressure and display pacing. These boundaries cannot identify the cause of the historical event.

Live VBO payload reached 6.88 MiB, the spatial index 24 KiB, sampled textures 37.16 MiB and viewport color/stencil 15.82 MiB. Process peak RSS was 102.33 MiB. GPU estimates exclude driver padding, in-flight transfers, swapchain images and compositor internals. Over all navigation frames, geometry uploads/rebuilds after the initial overview totaled 10 and material texture uploads totaled 0. A fresh revision that was edited while offscreen can first upload when it next becomes visible. These are architecture and authoring measurements on one adapter.

Reproduce the serial runs with `tools/verify-production.sh /tmp/n4-production` followed by `python3 tools/summarize-production.py /tmp/n4-production /tmp/n4-results`. The graphics measurements ran with GCC 11.4 Release and compiler warnings as errors.
