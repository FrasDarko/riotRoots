# N4 production renderer and native Foundry interface

## Production renderer

Foundry and the future game share SDL3 GPU. Vulkan is the verified Linux driver. The isolated GL benchmark remains available for development comparisons. N3C measured the 1080p tower at 6.37 ms median with SDL GPU versus 8.14 ms with GL on this Intel adapter. [Decision and architecture](ARCHITECTURE.md) · [N3C data](N3C-VERIFICATION.md)

The production layout reorders paint batches only across disjoint bounds. Touching bounds remain ordered. The first parity triangles and steel quad remain available to the loading silhouette. Blocks of 160 original ranges bound the scheduling search. Cropped structures with at least 16,000 vertices use a render-only index of contiguous groups of at most 32 triangles, including every fan anchor. The viewport expansion is one drawable pixel. A fully visible assembly skips the index scan. Retained surface spans with the same material share one binding and parameter update. The shader, exact openings and rear/front order remain shared. Overdraw from genuinely overlapping surfaces still contributes to shading cost. The normal pass submits without a fence or pixel readback.

### Same-device regression and benchmark

Three independent Release processes per layout render the N3C scenes on Intel HD Graphics 5500, Mesa 23.2.1, SDL 3.4.2 and X11. Each steady row contains 300 warm samples. Both layouts run the same SDL implementation with the same source assets, camera, lights and targets. Frame time spans material submission, material fence, offscreen composition and final completion. Device execution time is unavailable through this SDL API. Nineteen RGBA pairs passed pixel-for-pixel checks, including a full bridge, four crops, seven inspection channels, opposite lighting, the silhouette and overlapping planes. The comparison covers 4,864,000 pixel positions. [Pixel checks](../../assets/history/n4/pixel-checks.csv) · [Raw offscreen samples](../../assets/history/n4/offscreen.csv.gz) · [All distributions](../../assets/history/n4/scaling.csv)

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

One visible 1920 × 1080 X11 window exercised 3,600 consecutive frames. The scene contains a connected 40 m bridge and 15 separately authored structures with distinct geometry, seeds derived from their identities, slopes and bearing coordinates. The initial total is 180,288 vertices. The view alternates between a complete-yard overview, travelling across the yard, and continuous cropped pan/zoom along the bridge. Directional light varies every frame. Every 90 frames a real edit transaction changes a bridge endpoint. The 40 edits each regenerated one of the 16 islands. Samples end at return from SDL_RenderPresent. The event loop processes window events. GPU work can overlap across normal frames. Every sixtieth frame is separately identified by a material fence for profiling. There is no portable device timer or physical scanout timestamp. CPU RSS uses Linux process high-water accounting. [Window samples](../../assets/history/n4/window.csv.gz)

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

The 3,600-frame run began with 7,211,520 live mesh bytes, had 7,215,120 at frame 1,799 and ended at 7,215,120. Map, index and target payloads stayed constant across those samples. The Linux peak RSS counter read 104,784 KiB at each point. Process high-water accounting does not expose the current resident set or individual driver allocations.

### Extended resource run

A fresh process presented 18,000 Full HD frames on the same workstation, with 153.36 seconds inside measured frames and 200 local edits. All edits regenerated exactly one construction. The 17,799 navigation frames measured 7.98 / 13.48 / 16.53 / 31.24 ms (median / p95 / p99 / maximum), including periodic profiling fences. The maximum warm frame spent 29.10 ms waiting on the explicit profiling fence. The cold frame took 360.19 ms. Edit transactions measured 32.54 / 44.04 / 49.98 / 52.92 ms. Some compilations ran concurrently during this additional resource observation. [Extended per-frame trace](../../assets/history/n4/window-soak.csv.gz)

All 21 sampled texture uploads occurred during startup. Mesh payload began at 7,211,520 bytes, reached 7,217,040 and ended at 7,215,120. Map and target payloads stayed at 38,960,112 and 16,588,800 bytes. Index storage peaked at 24,576 bytes. The process RSS high-water counter was 252.40 MiB from the first sampled frame through the last, compared with 102.33 MiB in the first process. These peaks include startup and other process allocations. The editor retains authored snapshots for undo, with no configured history limit. Longer sessions with larger documents require separate memory measurements. Reproduce the extra run with `SDL_VIDEO_DRIVER=x11 ./build/linux-release/window_pacing /tmp/n4-soak.csv 18000`.

## Native workspace

Dear ImGui v1.91.9b supplies widgets, keyboard navigation, SDL3 input and SDL_Renderer3 composition. The GPU-backed SDL_Renderer and the shared painter use the same device. One reusable RGBA canvas lets the editor present tooltips and dialogs without rebuilding or redrawing the scene. The editor checks background material readiness without waiting. A cached cold silhouette is redrawn when its paint is ready. The legacy laboratory keeps its existing entry point. The pinned upstream distribution contains the MIT-licensed implementation and Apache 2.0 Roboto Medium. [Upstream SDL integration](https://github.com/ocornut/imgui/blob/v1.91.9b/examples/example_sdl3_sdlrenderer3/main.cpp) · [Font credits](https://github.com/ocornut/imgui/blob/v1.91.9b/docs/FONTS.md)

The default workspace has File, history and save actions, four editing tools, a canvas, a collapsible inspector and document feedback. A selected deck exposes its endpoints, span, plane, ID, actual planner decision, contacts, branches, arches and contributing mounts. Mounts and reservations support selection, translation and removal. The inspector lists the decks actually carried by a selected mount and the authored scope of a reservation. Display controls expose nine material channels, three preview lights, relief and guides. File and seed input, unsaved-change confirmation and help use native in-process dialogs. Unsupported material versions or software rendering disable material and light inspection. The dummy SDL driver also opened and captured the software silhouette.

### Recorded authoring session

A Release editor window received ordinary X11 pointer and keyboard input. The recording shows three flat/sloped surfaces, three mounts, one reservation, a moved deck vertex, reservation translation, undo/redo, support inspection, a global seed change, save, new document, reopen through File, albedo inspection, pan and zoom. The saved v3 document reconstructed successfully. Reopening it reproduced all 544,148 compared canvas pixels at 1200 × 720. The comparison excludes chrome and operation-specific save/open messages. The recording contains 90 timestamped window captures over 24.3 seconds, with identical successive images coalesced by WebP. [Editing recording](../../assets/history/n4/editing.webp) · [Recorded level](../../assets/levels/recorded/bearing-study.foundry.json)

| Workspace after saving | Selected deck and Why? | Material and light inspection |
|---|---|---|
| [![Saved workspace](../../assets/history/n4/workspace.png)](../../assets/history/n4/workspace.png) | [![Selected surface](../../assets/history/n4/inspector.png)](../../assets/history/n4/inspector.png) | [![Albedo view](../../assets/history/n4/display.png)](../../assets/history/n4/display.png) |

At 150% X11 content scale and 1× drawable density, a second session created three vertices, set seed 41, cancelled a dirty-document prompt, saved and reopened the result. Releasing a vertex drag over the inspector committed zero edits. A resize to 680 × 480 exercised the compact toolbar and scrolling inspector. The normal-scale workflow also resized to 740 × 490. A separate SDL dummy-driver check delivered a dirty-window close event to the production editor, cancelled it with Escape, repeated it and confirmed discard with both a pointer and ordinary Tab/Space navigation in separate runs. A repeat of the physical window-manager close check could not acquire desktop focus. The complete close sequence was verified with the dummy driver. On the single test display, physical per-monitor density transitions remain unverified. [Reopened workspace](../../assets/history/n4/reopened.png)

### UI cost and editing latency

The traced warm 1200 × 720 Release window received 120 pointer movements over its tools, followed by a move back to the canvas. The 355 resulting event and settling frames retained one document revision, produced **zero scene repaints** and spent zero time in scene drawing. With no document update or painter call, these frames also performed zero procedural rebuilds and zero scene buffer or material uploads. After settling, a two-second idle observation found zero additional editor frames. Changing the light and relief while viewing albedo also produced zero scene repaints. Returning to Lit and changing its light repainted the scene. A 913 × 598 RGBA canvas consumes about 2.08 MiB before driver overhead. [Raw hover frames](../../assets/history/n4/ui-hover.csv.gz)

| Measured interval | Samples | Median / p95 / p99 / maximum ms |
|---|---:|---|
| Host UI traversal, SDL geometry enqueue and workspace composition | 355 | 0.276 / 2.573 / 4.142 / 6.024 |
| Same UI-only frames through return from present | 355 | 0.94 / 4.10 / 5.43 / 6.52 |
| Interactive edit through first presented response | 12 | 20.89 / 56.81 / 56.81 / 56.81 |

The UI-only interval isolates the added workspace cost from scene drawing. It includes enqueue time and excludes presentation. Concurrent workstation activity and the window system affect the tails. The 12 edit samples include model and visualization work. The first material-backed structure can appear as a silhouette. After a second anchor edit superseded the first, the first fully painted frame arrived 92.28 ms after that second edit. The small edit sample gives a maximum rather than a stable tail estimate. [Per-edit trace](../../assets/history/n4/workspace-edits.csv)

### Scope and remaining limits

Open and Save As accept a typed path. The inspector supports direct canvas gestures and read-only metric inspection of their result. Narrow windows may require inspector scrolling or hiding it to enlarge the canvas. The shipped UI font atlas covers Latin and extended Latin text and selected punctuation. Other scripts in filenames may require additional glyph coverage. Physical presentation, multi-monitor DPI changes and native Windows input and packaging require hardware verification. The currently measured cold load and the historical 567 ms stall remain relevant to future profiling. Gameplay, physics and advanced architectural overrides remain deferred. [Windows verification checklist](WINDOWS-VERIFICATION.md)

### Build and regression verification

Both Linux presets built Foundry and riot-roots with GCC 11.4 and first-party warnings promoted to errors. Debug and Release each passed all 12 CTest groups. The full live reference stage verified the 27 stored SHA-256 fingerprints for A–I at seeds 7, 37 and 144. The extended stage verified 127 native requests, and the level stage reconstructed the saved and imported examples against the locked reference. New native checks cover stable IDs, translated mounts and reservations, deletion, history restoration and authored serialization. The recording's saved document also passed separate disk reconstruction.

The first-party clang-format and clang-tidy 13 targets passed. Clang documentation warnings were enabled and promoted to errors for the touched rendering and workspace interfaces. Four headless ASan/UBSan groups passed with leak checking enabled. An instrumented Vulkan window opened and painted the recorded level and exited without a sanitizer report, with libasan first and libX11 resident through process teardown as in N3B. Windows cross-compilation, Wine and physical Windows checks remain pending. [Build instructions](../../foundry/GUIDE.md) · [X11 lifetime investigation](N3B-VERIFICATION.md)
