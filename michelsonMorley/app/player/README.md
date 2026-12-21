# Aether Player

Run `aether-player` from the build's `bin` folder. Playback starts immediately. The player runs
the Aether simulation, renderer and scene reader without the workbench, document store or session.
The window opens at 960 × 622, with a 16:9 picture and a control strip. All changes are temporary.

| Input | Action |
| --- | --- |
| 1 to 6 | Loop Crawler Beam, Night Sequence, Moving Gate, Fog Chamber, Camera Edge or Neutral |
| Left and right arrows | Switch scenes and loop the selected one |
| A | Toggle the automatic tour |
| Space, R | Pause or resume, restart the scene |
| Hold and drag the left mouse button | Move an extra light in the scene, including while paused |
| W | In Fog Chamber, switch between the full wall and three slits |
| F, L, S, B | Toggle fog, lights, shadow casting by obstacles and bloom |
| H | Toggle higher detail for grid lighting and effect layers, including during pause |
| Q or minus, E or plus | Lower or raise the render resolution by one step, also available at the bottom right |
| T | Change the frame rate cap from 30 to 60 or back |
| Tab, F11, Esc | Hide or show controls, toggle fullscreen, quit |

The cap sets a maximum. Actual playback depends on the hardware and scene. The counter counts
newly presented preview frames. When the worker falls behind, the clock limits catch-up to keep
the controls responsive. Minimizing the window suspends playback.

The picture starts at 480 × 270. Switch resolution even while paused to compare the same frame.
F11 and Tab together fill a 16:9 screen with the picture. Resizing the window scales the view of
the current render. The simulation keeps its history across all presets.

On the GPU, Fog Chamber and Moving Gate use the exact positions of opaque rectangular walls
to shade every output pixel. The light radius controls how quickly the shadow edge softens with
distance. Press W in Fog Chamber to open the slits. Directional housings, smoke, luminous
particles and more complex geometry use the transfer grid. Its default limits include the view margin.

Press H or start with `--detail` to use the Medium picture profile with a 512 × 336 transfer
limit at any resolution. This can lower the frame rate considerably on older GPUs. The simulation
stays at Low. In Fog Chamber and Moving Gate the per-pixel shadows are already on by default.

| Render resolution | Maximum light grid |
| --- | --- |
| 384 × 216 | 96 × 63 |
| 480 × 270 | 128 × 84 |
| 640 × 360 | 160 × 105 |
| 960 × 540 | 192 × 126 |
| 1280 × 720 | 224 × 147 |
| 1600 × 900, 1920 × 1080, 2560 × 1440 | 256 × 168 |

Build and run from the checkout with the MichelsonMorley build option enabled.

```sh
cmake --build --preset release --target aether-player
build/release/bin/aether-player --scene night-sequence --resolution 1280x720
build/release/bin/aether-player --scene fog-chamber --slits --resolution 960x540
build/release/bin/aether-player --hidden --scene moving-gate --step 60 --frames 3 --resolution 1920x1080 --clean-capture gate.png
```

The six scene IDs are `crawler-beam`, `night-sequence`, `moving-gate`, `fog-chamber`, `camera-edge`
and `neutral`. The hidden mode requires a finite frame count and leaves 250 ms between samples.
Use `--resolution WIDTHxHEIGHT` with a preset from the table. With a finite `--frames` count,
`--capture` saves the last window frame including the controls. `--clean-capture` saves the
picture at its render resolution without the interface. The player reads the staged effects,
scenes, fonts and compiled Aether shaders from `assets` beside its executable. On Windows, keep
`SDL3.dll` beside it too.
