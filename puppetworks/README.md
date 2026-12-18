# Puppetworks

The character and movement workbench: the batter in her skin, posed by the engine's rig and moved by
its movement, with the tools to look at her, tune her and test her. It is the desktop successor of the
animation prototype's pages (`tools/rig.html` and the playground's curve editors) and is built from the
same engine code the game runs.

```sh
build/release/bin/puppetworks                         # the Rig page
build/release/bin/puppetworks --page curves --demo    # the Curves page, her scripted run
build/release/bin/puppetworks --page rig --frames 90 --hidden --capture rig.png
```

Options: `--page rig|curves`, `--frames N` (that many frames of 1/60 s, then quit), `--capture file.png`
(the window after the last frame; 60 frames unless `--frames` says), `--hidden`, `--demo`, `--version`.

```
puppetworks/
  app/        main(), the command line (options), the window, its tabs and the frame loop (shell)
  workbench/  head-less, unit-tested, no SDL or ImGui: what the pages edit and run
                rigBench       the Rig page's batter: generator, applyStyle, lookAt, solve
                rigChecks      its self tests: the body's checks, the gait's quality measures
                movementTuning everything the Curves page edits, as one plain struct; the engine model of it
                curveCharts    the speed, jump and climb charts as toolkit::Graph descriptions and their drags
                playground     the Curves page's floor and hill, her body, animator and actions
                viewing        the view's geometry: oblique picture and orbit, light, the overlay
  view/       the character view: her skins on the GPU (wardrobe), her picture and overlay (characterView)
  pages/      one class per tab (rigPage, curvesPage), the page interface and the list of pages
  tests/      the workbench's unit tests and the window's smoke tests
```

The generic widgets - the ImGui lifetime, the graph editor, the parameter panel - are in
[../toolkit](../toolkit/README.md), shared with Foundry.

## The pages

**Rig.** Everything of `tools/rig.html`: the animation (a named pose, the idle with its exertion, the walk
and run with speed buttons, a speed, Accelerate and Brake), the facing (Right, Camera, Left, Turn, a
slider) and the style, playback (pause, a frame, 1x, 1/4x, 1/10x) with the prototype's status lines, the
camera cheat and the joint limits and clavicle rhythm, a look-at point, the joint editor and the self
tests. Keys: Space, `.`, Up / Down, T, 1 2 3. Its pipeline is `RigBench`'s: a generator
(`biped::grounded`, `idle`, `gait`) -> `applyStyle` -> `lookAt` -> `solve`.

**Curves.** The speed curve (Run / Walk), the jump curve (Jump / Double) and the climb rhythm as graph
editors, each with its presets, "Defaults" and a live marker where she is on it now; the physics panel
(`platformer::paramSliders()` in groups); the batter on a floor with a 2.5 m hill, driven by the keyboard
or a gamepad (`prkos::input`; the keys are listed on the page) or by the demo. Edits stay in memory: the
movement is one `MovementTuning` and nothing is written to disk.

## The character view

`CharacterView` (view/characterView.hpp) draws the batter in the chosen skin through
`PainterlyRenderer::drawModels` under a `PlainLight` into a texture of its own, shown as an ImGui item, and
draws the overlay over it. A page gives it a `ViewScene` each frame (her body and solved pose, the pivot,
what to follow, the ground) and calls `controls(body)` where its panel wants the Skin, Display, Light and
View groups:

```cpp
CharacterView view(context.renderer, context.painter, *context.wardrobe);
view.draw("##her", {width, height}, {.body = &body, .solved = &solved, .pivotM = pelvis,
                                     .followM = {pelvis.x, -1.0}});
view.controls(body);
```

The renderer draws one model picture per frame, so a page has one view; only the open page draws. The
oblique px and the orbit are laid into her palettes (workbench/viewing.hpp), not into the renderer.
Without a GPU the view draws her skeleton.

## Adding a page (the Course page)

1. `pages/coursePage.hpp` and `.cpp`: a `final` class deriving from `Page` (pages/page.hpp) with
   `name()` (`"course"`, what `--page` takes), `title()` (`"Course"`) and `frame(const PageFrame&)`,
   which lays out the page in the current ImGui region. Its constructor takes the `PageContext` (the
   renderer, the GPU renderer or null, the shared `Wardrobe`, `--demo`).
2. What it runs and edits goes into `workbench/` (head-less, with a case in tests/workbenchTests.cpp);
   the page only draws and forwards input.
3. One line in `pages/pages.cpp`, in its tab's place; a `puppetworks.gui.course` smoke test in
   tests/CMakeLists.txt beside the others. No empty page: add it when it does something.

Widgets to use:

- **Graph editor** (`toolkit/graphEditor.hpp`): describe the chart as a `toolkit::Graph` every frame
  (`GraphBuilder`: traces, rules, lanes, handles with drag limits, labels, the live `marker`), call
  `toolkit::graphEditor(id, graph, drag, width, height)` and act on its `GraphEvents` (grabbed, dragged
  with the value in plot units, released). The axes stay still while a handle is dragged. See
  `CurveChart` and `ClimbChart` in workbench/curveCharts.hpp.
- **Parameter panel** (`toolkit/paramPanel.hpp`): `toolkit::paramGroup(title, values, defaults, sliders)`
  over a table of sliders (a member pointer, label, range, step, unit, units per shown unit - the shape of
  `platformer::ParamSlider`) draws a collapsible group with a changed mark and a reset arrow per row and
  "Defaults"; `toolkit::paramSlider(spec, value, default)` for one row.
- **Character view**: as above; set `view.view`, `view.display` and `view.defaults` for the page's framing.

## Tests

`puppetworks.workbench.*` (the workbench's units), `puppetworks.version`, `puppetworks.unknown-option`,
and `puppetworks.gui.rig` / `.curves` (each page for 30 frames in a hidden window; label `gui`, skipped
with exit code 77 where there is no desktop session).
