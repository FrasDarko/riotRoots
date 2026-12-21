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
| Q | Switch between 480 × 270 with a 128 × 84 light limit and 384 × 216 with a 96 × 63 limit |
| T | Change the frame rate cap from 30 to 60 or back |
| Tab, F11, Esc | Hide or show controls, toggle fullscreen, quit |

The cap sets a maximum. Actual playback depends on the hardware and scene. The counter counts
newly presented preview frames. When the worker falls behind, the clock limits catch-up to keep
the controls responsive. Minimizing the window suspends playback.

Build and run from the checkout with the MichelsonMorley build option enabled.

```sh
cmake --build --preset release --target aether-player
build/release/bin/aether-player --scene night-sequence
build/release/bin/aether-player --hidden --scene moving-gate --step 60 --frames 3 --capture gate.png
```

The six scene IDs are `crawler-beam`, `night-sequence`, `moving-gate`, `fog-chamber`, `camera-edge`
and `neutral`. The hidden mode requires a finite frame count and leaves 250 ms between samples.
The optional capture saves the final frame with its controls. The player reads the staged effects,
scenes, fonts and compiled Aether shaders from `assets` beside its executable. On Windows, keep
`SDL3.dll` beside it too.
