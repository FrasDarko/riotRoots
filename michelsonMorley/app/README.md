# app

MichelsonMorley's process and window: `main()`, the command line, the shell (window, graphics device,
Dear ImGui, the frame loop, captures) and the one object that wires the studio's services together.

| File | Gives you |
| --- | --- |
| `main.cpp` | options, `--version`, the shell; usage and exit 2 on an unknown option |
| [`player/main.cpp`](player/README.md) | standalone read-only playback of Aether scenes with a movable light, playback controls and optical switches |
| `options.hpp` | accepts `--content`, `--open`, `--workspace`, `--step`, `--channel`, `--frames`, `--hidden`, `--capture`, `--clean-capture`, `--demo`, `--no-session`, `--gpu-report`, `--quick`, `--gpu-compare`, `--gpu-display`, `--scene`, `--version` |
| `shell.hpp` | the window (1600 x 940, at least 1100 x 680), the frame loop, quitting through the unsaved-documents dialog, captures of the window or of the preview alone; exit 77 without a desktop |
| `workbench.hpp` | the composition: jobs, watcher, catalog, documents, recovery, session, pictures, the GPU path, the preview; the workspaces, their selections, the active document of each kind, messages and dialog requests. Its file comment says how a workspace's panels and viewport tools are added |
| `gpuPreview.hpp` | runs Aether on the compositor's GPU device or a standalone device, shares the pipelines between the preview worker and the lab, and caches the playback backdrop |
| `tests/gpuDisplay.cpp` | checks the GPU worker, texture lifetime, HDR fallback and final pixels through the hidden SDL compositor in `michelsonMorley.gui.gpu-display` |
| `gpuReport.hpp` | `--gpu-report` writes the full comparison with charts. `--gpu-compare` samples playback and `--gpu-display` compares display paths. Both short comparisons pause between frames and write `compare.json` and stills. |
| `preview.hpp` | the preview as the window runs it: Preview Solo or the scene, the scenario from the documents, the clock and seed, the worker's requests (small and Low while playing), the newest picture; runs aside for comparisons that never become the shown result |
| `compare.hpp` | the A/B bench: slots A and B, comparison runs one after another on the preview's worker with retry and incomplete marks, restoring selection and playback, the apply lock, export to `captures/` |
| `workspace.hpp` | what a workspace is: its left, right and bottom regions, toolbar, viewport bar, dialogs, shortcuts, the work it does every frame whether shown or not (`background`), the document kind it saves and its viewport tools |
| `viewportTool.hpp` | a viewport tool: pointer events in plane coordinates, an overlay drawn after the picture, Esc |
| `layout.hpp` | the regions of the window, their splitters and collapse buttons |
| `demo.hpp` | scripted flows for pictures (`--demo effect`, `effect-fields`, `effect-texture`, `effect-play`; the Scene workspace's `scene`, `slit-wall`, `slit-wall-place`; the Lighting workspace's `lighting`, `compare`, `experiment`; the Performance workspace's `profile` and `lab`, in `performanceDemo.cpp`; the graphics device's `device-reset` and `device-lost`, in `deviceDemo.cpp`) |

```sh
build/release/bin/michelson-morley                              # the session's documents and workspace
build/release/bin/michelson-morley --open effects/furnace-burst.json --step 9
build/release/bin/michelson-morley --no-session --demo effect --frames 90 --capture effect.png
```

Captures and GUI tests run one at a time on the CPU Vulkan driver
(`VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json`), the window made at its final size.
