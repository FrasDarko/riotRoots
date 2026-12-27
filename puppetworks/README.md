# Puppetworks

The character and movement workbench: the batter in her skin, posed by the engine's rig and moved by
its movement, with the tools to look at her, tune her and test her. It is the desktop successor of the
animation prototype's pages (`tools/rig.html` and the playground's curve editors) and is built from the
same engine code the game runs.

```sh
build/release/bin/puppetworks                         # the Course page
build/release/bin/puppetworks --page course --demo    # a scripted pitch, swing, run and two edits
build/release/bin/puppetworks --page course --course movement-level
build/release/bin/puppetworks --page layers           # the Layers page: her layered animation
build/release/bin/puppetworks --demo --strip strip.png --hidden   # twelve pictures of its strike in a salto
build/release/bin/puppetworks --page curves --demo    # the Curves page, her scripted run
build/release/bin/puppetworks --page rig --frames 90 --hidden --capture rig.png
```

It starts with the default movement, `assets/movement`, and the Model D skin.
On the Rig page, open **Body shape** to adjust the waist, hips, thighs and front and back depths
in centimetres. **More measurements** includes the chest, limbs, hands, mask, crest, vest, belt,
shorts and boots. All 23 settings allow ±5% around the authored value. Release a slider
to rebuild the skin. The preview lasts for this session and follows
the same character across pages. **Reset shape** restores the authored sections.

Options: `--page course|layers|rig|curves`, `--course name|file.json` (a course of `assets/courses`, or a file),
`--frames N` (that many frames of 1/60 s, then quit), `--capture file.png`
(the window after the last frame; 60 frames unless `--frames` says), `--strip file.png` (the Layers page's strip,
likewise), `--speed X` (the playback's, 0.05 to 2), `--hidden`, `--demo`, `--version`.

```
puppetworks/
  app/        main(), the command line (options), the window, its tabs and the frame loop (shell)
  workbench/  head-less, unit-tested, no SDL or ImGui: what the pages edit and run
                playback       how fast everything the workbench shows plays, paused or a frame at a time
                rigBench       the Rig page's batter: generator, applyStyle, lookAt, solve
                layerBench     the Layers page's batter: any state of the layered animation, held or scrubbed
                layerStrip     twelve moments of what that page shows, played one after the other
                arcHandles     the bat's arc as ways and handles over her, and what a drag does to it
                rigChecks      its self tests: the body's checks, the gait's quality measures
                movementTuning everything the Curves page edits, as one plain struct; the engine model of it
                curveCharts    the speed, jump and climb charts as toolkit::Graph descriptions and their drags
                playground     the Curves page's floor and hill, her body, animator and actions
                sharedTuning   every tuning the Course and Curves pages edit, in one struct
                courseEditing  the course editor: tools, snapping, simplify, undo (100 deep)
                courseView     the course view's camera (zoom at the cursor, pan, follow), triangles, path cuts
                playfield      the course, its raster and the play session on it; edits keep the game running
                players        the players setting: how many, and which control source drives which
                swingMarks     the bat's trail, the contact and the hit and bounce marks
                playInfo       the explanatory texts of the Crawler, swing, pod and timing cards
                reactionTest   the "Measure my reaction" test
                movementAnalysis PuppetMaster's measurement beside the page, its state and its export
                movementExporter "Export as default": the tuning measured and written, the former one kept
                viewing        the view's geometry: oblique picture and orbit, light, the overlay
  view/       the character view: her picture and overlay (characterView); the course view: lit models,
              the course and the overlays on one transform (playView, playOverlay). The skins on the GPU
              (wardrobe, machines) and a session's placement as models (cast) are the game's:
              `seedAndSprocket/stage`. stripSheet lays a strip out, shaded and as silhouettes
  pages/      one class per tab (coursePage, layersPage, rigPage, curvesPage), the movement cards both the Course
              and Curves pages show (movementCards), the layered animation's panels (layersPanel), the
              bat's arc over the picture (arcEditor), the bar under every page (playbackBar), the page
              interface and the list of pages
  tests/      the workbench's unit tests and the window's smoke tests
```

The generic widgets - the ImGui lifetime, the graph editor, the parameter panel - are in
[../toolkit](../toolkit/README.md), shared with Foundry.

## The pages

**Playback** is one setting for all of them, in the bar at the window's foot: Pause / Play, one frame, and the speed
from 0.05x to 2x as a slider and as buttons. On every page P pauses, `.` plays one frame and Page Down / Page Up go
through the speeds.

**Export as default**, at the right end of that bar, makes the batter as she is tuned now, on whatever page, the one that the
game, Foundry and Puppetworks start with. It measures what she can do (a few seconds; the pages go on) and writes the
three files of `assets/movement`: `play-tuning.json`, `play-animation.json` and `movement-profile.json`
(`play/defaultMovement.hpp`). The files that were there are copied to `assets/movement/backups/<date and time>` first and
nothing is written if that fails; to go back, copy them into `assets/movement` again. A running game follows at once.
The seed kinds and the sizes of the Crawler's body are not part of it. Marks and "Defaults" on the panels go by the
build's own numbers: put everything back to them and export, and the default is the build's movement again.

**Rig.** Everything of `tools/rig.html`: the animation (a named pose, the idle with its exertion, the walk
and run with speed buttons, a speed, Accelerate and Brake), the facing (Right, Camera, Left, Turn, a
slider) and the style, the prototype's status lines, the
camera cheat and the joint limits and clavicle rhythm, a look-at point, the joint editor and the self
tests. Keys: Space (pause), Up / Down, T, 1 2 3. Its pipeline is `RigBench`'s: a generator
(`biped::grounded`, `idle`, `gait`) -> `applyStyle` -> `lookAt` -> `solve`.

**Layers.** The batter as the engine's layered animation (`prkos/motion/layers`) puts her together, by the game's own
code: standing, running, sliding down a wall or one of the shapes in the air, facing either way. A run is scrubbed by the phase of its
stride, the air by the vertical speed; a change of the speed along throws her off balance, as in the game. The list of the layers has mute, solo, weight and what
each takes of the time; below it are the numbers of
the shapes, those of a strike too, of when they change and how long a change takes. "Strikes" lays a strike over whatever she does, aimed
ahead, up or down, played again and again or held at a time from its contact; the bat's arc is drawn over her with
its contact, and its keys are dragged with the mouse: elbow, hand and tip. It is the arc as it is for her upright: turned
over, her arm leaves it after the contact and goes on with her body. The orbit shows it with the plane of play.
"Strip" saves twelve pictures side by side, shaded and below that as black silhouettes: a strike from its press on
with its contact marked, a stride, a turn over, a jump by its vertical speed - as the view is set, orbit too. Steep
slopes and hopping over somebody are not here: they need a level, which the Course page has.
The numbers are the Course page's and, through the file, a
running game's. Key: Space (pause).

**Curves.** The speed curve (Run / Walk), the jump curve (Jump / Double) and the climb rhythm as graph
editors, each with its presets, "Defaults" and a live marker where she is on it now; the physics panel
(`platformer::paramSliders()` in groups); the batter on a floor with a 2.5 m hill, driven by the keyboard
or a gamepad (`prkos::input`; the keys are listed on the page) or by the demo. The movement is one
`MovementTuning`, the Course page's too, and is written by "Export as default" and with that page's settings.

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

**Course.** The page the tool opens on: the animation prototype's playground, on `seedAndSprocket::play`
(the game's rules, head-less) and the engine's models. A course of solid polygons is drawn as in the
prototype (a background, a 1 m grid, the fill) with lit 3D models of every batter (with bat) and Crawler
over it, and the seeds, their predicted paths and ghosts, the swing's arc and marks, the shot arrows, the
timing bar and the hit and bounce marks drawn over that, all on one view transform.

- *Editing:* Rectangle, Polygon (click corners; a click near the first, a double click or Enter closes),
  Freehand (a stroke simplified by Ramer-Douglas-Peucker), Erase (the topmost shape under the pointer) and
  Place player; "snap to 4 cm" (whole units, else quarter units); the wheel zooms at the cursor, a right or
  middle drag pans, Follow player; Undo, 100 deep. An edit rasterises the course again and the session
  carries on; only Place player and loading a course respawn. Default course, Movement level, Test level,
  Obstacle level, Crawler level and Flat floor only load the courses of `assets/courses`; Export / Import JSON
  take a path (default `course.json` in the working folder; no native dialogs).
- *Movement level* is where a change of movement or of its animation is tried: hills of every slope up and
  down, smooth and rough, waves and bends, a cliff over a slope, walls, ledges and flat run-ups with seeds.
  Hold a direction and she gets through it in three quarters of a minute; only the cliff from below, the face of
  76 degrees and the low roof need a jump. (`game.layered.course` plays it like that.)
- *Playing:* the keyboard drives source 0 and a gamepad source 1 through `prkos::input`; the Players panel
  sets how many batters and Crawlers there are and which source drives which. Pitch a pod, Clear the pods
  and Respawn are on the page.
- *Panels:* Crawler, Bat swing, Seed pod and Hit timing from `play`'s slider tables, the seed kind, the
  movement cards (speed curve, jump curve, climb rhythm, physics) shared with Curves on one tuning, and
  "Measure my reaction", which sets the timing's reaction time from a 12-flash test.
- *Movement Analysis:* `Run Analysis` measures the batter as tuned now (`seedAndSprocket/puppetMaster`), on
  courses of its own and beside the page: the course and the game on it go on. The table tells what was
  measured, what she has no ability for and what failed (the reason is in the tooltip); the ways of her feet are
  drawn over the course from where she last stood, so a ledge can be judged by standing at it. `Export JSON`
  writes the profile Foundry's rulers and playgrounds read. An edit of her movement puts the result out of date:
  it is drawn faint and cannot be exported until it is measured again. The Crawler's abilities are read off its
  tuning.
- *Keys:* 1-5 pick the tools, Enter, Backspace and Esc work the shape being drawn, Ctrl+Z undoes;
  the movement keys are listed on the page. `--demo` runs the analysis and plays a pitch, a swing, a run and a jump, then
  draws a rectangle and a freehand shape ahead of the batter, undoes them and starts again.

- *Layered animation:* whether the batter is drawn by the engine's layers (`prkos/motion/layers`) or by the earlier
  animation, and Save, Open and "save every change" of what the layers go by (default `play-animation.json`), which a
  game started with `--practice` or `--animation` follows.
- *Settings for the game:* Save and Open write and read the numbers that differ from the build's
  (`play/tuningFile.hpp`, default `play-tuning.json` in the working folder). With "save every change" a game started
  with `--practice` in the same folder, or with `--tuning` and that file, follows the sliders. The seed kinds and
  the Crawler's sizes are not in it.

Nothing else is saved to disk by the page except what its two Export JSON buttons, Layered animation and the bar's
"Export as default" write.

## Adding a page

1. `pages/xPage.hpp` and `.cpp`: a `final` class deriving from `Page` (pages/page.hpp) with `name()` (what
   `--page` takes), `title()` and `frame(const PageFrame&)`, which lays out the page in the current ImGui
   region. Its constructor takes the `PageContext` (the renderer, the GPU renderer or null, the shared
   `stage::Wardrobe`, `stage::Machines` and `SharedTuning`, the asset folder, `--demo`).
2. What it runs and edits goes into `workbench/` (head-less, with a case in tests/); the page only draws
   and forwards input.
3. One line in `pages/pages.cpp`, in its tab's place; a `puppetworks.gui.x` smoke test in
   tests/CMakeLists.txt beside the others. No empty page: add it when it does something.

Widgets to use:

- **Graph editor** (`toolkit/graphEditor.hpp`): describe the chart as a `toolkit::Graph` every frame
  (`GraphBuilder`: traces, rules, lanes, handles with drag limits, labels, the live `marker`), call
  `toolkit::graphEditor(id, graph, drag, width, height)` and act on its `GraphEvents` (grabbed, dragged
  with the value in plot units, released). The axes stay still while a handle is dragged. See
  `CurveChart` and `ClimbChart` in workbench/curveCharts.hpp.
- **Parameter panel** (`toolkit/paramPanel.hpp`): `toolkit::paramGroup(title, values, defaults, sliders)`
  over a table of sliders (a member pointer, key, label, range, step, unit, units per shown unit - the shape of
  `platformer::ParamSlider`) draws a collapsible group with a changed mark and a reset arrow per row and
  "Defaults"; `toolkit::paramSlider(spec, value, default)` for one row.
- **Character view**: as above; set `view.view`, `view.display` and `view.defaults` for the page's framing.

## Tests

`puppetworks.workbench.*` (the workbench's units; `playTests.cpp` holds the Course page's: editor, camera,
triangles, reaction test, texts, players, playfield, marks), `puppetworks.version`,
`puppetworks.unknown-option`, and `puppetworks.gui.course` / `.layers` / `.rig` / `.curves` / `.layers-strike` (each page for 30 frames in a hidden window; label `gui`, skipped
with exit code 77 where there is no desktop session).
