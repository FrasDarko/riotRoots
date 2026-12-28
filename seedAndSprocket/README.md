# Seed & Sprocket

The game. It is built on [Prkos Engine](../prkosEngine/) and plays levels saved by
[Foundry](../foundry/); it contains only what is specific to *this* game.

For decorative grass, moss and flowers, enable **Show in game** in the
[Foundry vegetation menu](../foundry/GUIDE.md#vegetation), apply and save. This leaves collision,
spawns and gameplay unchanged. Existing levels load without planting work.
The [Nursery example](../assets/levels/examples/nursery.json) uses the five-species mix.
For a close view of the rose and poppy, run
`build/release/bin/seed-and-sprocket assets/levels/examples/nursery.json --focus 11.6 -0.5 3`.
The camera switches between 3D organs, projected flowers and distant coverage.
The same daylight correction applies to all three views.

```sh
build/release/bin/seed-and-sprocket                                          # the example level (assets/levels/examples/rock-gallery.json)
build/release/bin/seed-and-sprocket path/to/level.json                       # any level saved from Foundry
build/release/bin/seed-and-sprocket --frames 600                             # run 600 frames, print frame timings, exit
build/release/bin/seed-and-sprocket --frames 60 --capture shot.png --hidden  # save a picture, no window
build/release/bin/seed-and-sprocket --detail half                            # paint the rock at half the screen's resolution
build/release/bin/seed-and-sprocket --target-fps 120 --least-detail half     # hold 120 frames a second, if need be with softer rock and shadows
build/release/bin/seed-and-sprocket --focus 22 42 16                         # free camera on the point (22, 42), showing 16 m across
build/release/bin/seed-and-sprocket --spawn 31 14 --batters 2 --crawlers 2   # start at (31, 14) m; a second batter and Crawler for the first gamepad
build/release/bin/seed-and-sprocket --skin protagonistica-b                  # another skin of the batter
build/release/bin/seed-and-sprocket --crawler-skin prototype                 # the earlier generated Crawler
build/release/bin/seed-and-sprocket --batters 0 --crawlers 1                 # drive Crawler J immediately
build/release/bin/seed-and-sprocket --demo --frames 75 --hidden --capture a.png   # a scripted player: a pitch, a swing, a run, a jump
build/release/bin/seed-and-sprocket --day 30 --day-start .75                 # a day and a night in 30 s, starting at midnight
build/release/bin/seed-and-sprocket --day 0 --no-lamps                       # the level's own sun, standing still, and no lamps
build/release/bin/seed-and-sprocket --lantern-hall --lighting assets/lighting/default.json   # light the rooms by this plan; F9 reads it again
build/release/bin/seed-and-sprocket --demo --frames 300 --hidden --sync      # frame timings with the GPU's work in them
build/release/bin/seed-and-sprocket --focus 60 10 8 --route pan20 --hidden   # a measured trip of the camera: holes, stand-ins, late tiles
```

You play a batter and a Crawler standing on the level's ground. The camera follows the one the keyboard
drives. Characters start at `--spawn`, otherwise at the start of the level's first walkable line; a click in
the level moves the start of the one you drive (with F and a click you are anywhere in the level at once).

The game and `--practice` start in fixed moonlight (`--day-start .56`). The moon shines from behind
the rooms on the left, casting shadows of the rear window and skylight ribs across the floor.
Use `--day-start .06` for morning sunlight at the same angle. Use `--day S` for a moving day lasting S
seconds or `--day 0` for the level's authored light. In a level without lamps six lanterns hang along the
ground around where play starts. Each eye casts light in the direction the head faces, even during
wall jumps and turns. Use `--no-lamps` to switch off the eye beams and lanterns. See
[performance](../docs/PERFORMANCE.md) for the cost on slower GPUs.

When frames are late for two seconds on end (60 a second, `--target-fps`), the game draws coarser: the shadows
down to half the resolution, the rock only if `--least-detail` allows it. It takes a step back that did not
help, and returns to the full quality when there is room. The log says each time why and what came of it, the
corner with the frame rate what is lowered. `--without quality` fixes it.

| Keys | |
| --- | --- |
| A D or left right | run or reach for a platform while jumping toward it |
| Z, K or Space | jump, and again in the air for a salto (the Crawler needs a run-up). Jump pushes the batter off a ledge. Space also releases the Crawler from a wall or ceiling |
| W S or up down | aim the swing. Down lets go of a ledge. W and up also make the Crawler jump |
| J or X | swing the bat, at full strength every time |
| B | the Crawler throws a seed to the batter |
| C | the batter's aerial; Shift walks |
| left click | put the one you drive there: in the air it falls, in rock or too close to it it goes to the nearest place with room. It starts there from now on, and a free camera follows it again |
| right click | trigger a plasma explosion at the cursor in `--lantern-hall` or `--demo` |
| R | respawn the one you drive, at its start or where you last clicked |
| Tab | drive the other of the batter and the Crawler |
| Left or right Ctrl | switch between Model D and Design B once per press, keeping the pose and position. Start with `--skin design-b` for the earlier look. |
| V | free camera (arrows or WASD fly it, the characters stand); V again: it goes back and follows |
| F | frame the whole level (free camera) |
| mouse wheel, Q / E | zoom |
| − / + or F1 / F2 | reduce or increase fog density by 0.02, from 0 to 3. The grass lab keeps F1 and F2 |
| Home | reset fog to the level or the launch value of `--fog` |
| F9 | light the rooms by the plan's file as it is now (not in the grass lab) |
| F3 | show or hide the frame rate and the keys, hidden at the start (top left: frames a second, the time a frame takes, rock tiles in view that are late) |
| Esc | quit |

If a jump falls short, hold the direction toward the platform. The batter catches a reachable edge
and pulls herself up when she has room to stand. You can release the direction after the catch.
Before her weight goes over the edge, press away or down to drop, or jump to push off. Hold down
as you approach a wall to skip the catch.

Crawler J is the default skin. Press Tab to drive it and change direction with A and D. The two
lamps look around independently at rest, sometimes tapping their brims together. The stalks lag
as the machine accelerates, and the eyes look ahead around corners onto walls and ceilings.
The core brightens with speed.

To jump with the Crawler, run along the ground until you are moving faster than a walk, then press
jump. It carries its speed into the air. Holding jump through the landing does not start another jump.

A gamepad plays too: the d-pad or left stick runs, South jumps, East lets go, West or the right trigger
swings, North is the aerial, the left shoulder walks, the right shoulder throws, Back respawns, Start
switches. With one batter it joins the keyboard's player; with `--batters 2` (or `--crawlers 2`) the first
gamepad plays the second one.

While a level loads, a bar shows what is being done, the share that is done and about how long is left.
The game remembers how long each level took on this computer. Before the first time it estimates from the
number of rooms. Lantern Hall takes about a minute. Closing the window ends the loading.

## Lantern Hall

Run from the repository root.

```sh
build/release/bin/seed-and-sprocket --lantern-hall
```

Both characters start in the hall of the fourth house. The light of the night comes from behind the buildings at day phase
0.72: it shines through the rear windows on floors, platforms and characters, and a smaller share of it
falls from the front. Above the ground light strips hang under ceilings and platforms and on the walls of the
halls; the buried houses are dark but for dim lights at openings, in tunnels and under some platforms.

The level is grown by [warren](../prkosEngine/procgen/warren/README.md) from one seed and the batter's
measured movement: 270 rooms from 4 m cells to halls over 25 m wide. Six houses stand over the canyon,
joined by four bridges and a tunnel through a hill. Under five of them lies another, at the end of a tunnel through
a floor of the one above, and tunnels join the buried ones to each other. Rooms meet through doors at
different heights, hatches, shared corners and slanting ramps.

To go up, stand under a hatch, hold jump and steer onto the lip. The 2.65 m hatches are wider than the
2.13 m Crawler. `game.lantern-hall` checks that the level is the one its seed gives and has the batter's
controller make all its 370 jumps and walk its 61 bridges, tunnels and ramps both ways.

To play another one, choose a seed and write it over the level (then set `levelSeed` in
`tests/lanternHallTests.cpp`, or pass both to the test):

```sh
build/release/bin/warren_tests write build/release/movement-profile.json assets/levels/demos/lantern-hall.json 25
build/release/bin/lantern_hall_tests build/release/movement-profile.json assets assets/levels/demos/lantern-hall.json 25
```

Use **F** to frame the level, **V** to return to the character, the wheel to zoom and **Tab** to
switch character. **F3** toggles timings and the current lamp count. **F4** toggles character
shadows in fog and **F6** toggles fog occluders. Both leave surface shadows in place.
Press **B** for a pitch, then swing with **J**. Add `--demo` for the scripted pitch and run.
Use `--focus 21 -6 30` for the first hall, `--focus 36 -16 72` for its house, `--focus 40 22 84` for
what lies under it or `--focus 0 0 545 --size 1920 410` for the whole level.
With an ATLAS build, `--atlas stress` adds bursts.

Glowing pollen orbs 25 cm across float along the floors, up to 160 of them. Those in the picture and in the
same room come slowly to the character in play. In a swing she gets ready for 100 ms and
hits the nearest one before her 70 ms after that: straight ahead or, with the up or down key, 60° up or down, and at another orb that stands near that way. A short
press is a full swing, and one press is one swing, however long the key is held. The orb flies
straight at 2.2 times her running speed, comes back 5 times from walls, floors and ceilings, and explodes in its
own colour, with shards in the colours of the rainbow, at the next.
On its way it sends off every orb it runs into; shards in all colours fly from there, but neither explodes by it.
It leaves a glowing streak on its way, which lights what it passes (`assets/effects/pollen-streak.json`); the
bat's swing lights its surroundings too (`swing-light.json`). While one is in reach,
a ring of shards turns about it. For each of the three aims - ahead, up, down - by which it would run into another,
the way there draws itself in shards and streams on, and a ring turns about that one too. The way of the aim held now
stands out: more and larger shards, flashes along it. They are the shards of
`pollen-burst.json`: change them there and the marks and the shards of a collision change too.
None comes back after its burst: those that float divide, every 6 seconds or so, up to 6 in a room or as many as the
level says for it, and the two part to 4 m from each other. None leaves its room: doors are walls to them. When the
last that floats in a room is sent off, "ROOM CLEAN" stands over the picture for a moment. They do no harm yet.
`--enemies N` changes their number (0 to 400) and puts
them into any other level too. Runs with `--frames` or `--route` have none unless it is given. See
[enemies](enemies/README.md).

Rooms and tunnels under the ground without windows are lit as at night, whatever the hour outside; some
daylight comes in through openings.

The rooms are lit by a plan of rules, `assets/lighting/default.json`: strips above the ground, and under it only
dim lights in the openings, in tunnels and under some platforms. The light from the batter's eyes shows the
way. To change the plan, start with `--lighting assets/lighting/default.json`, edit the file and press **F9**
([interiors](../prkosEngine/procgen/interiors/README.md)).

## The default movement

How the batter moves, swings and is animated is read from `assets/movement` as the game starts, in every level.
Puppetworks writes it: "Export as default" at the foot of its window, from whatever page. The former one is copied to
`assets/movement/backups` first, by date and time; a game that runs follows at once. The files say what differs from the
build's own numbers, which `--built-in-movement` keeps to (the tests do). See `play/defaultMovement.hpp`.

## Practising moves

```sh
build/release/bin/seed-and-sprocket --practice
```

opens three rooms (`demos/three-rooms.json`): a hall, a narrow tower, and through a tunnel a room under the ground
twice as large as the hall. Three of its platforms are reached by jumps, the three high ones only with the help of a
wall. The rooms start full of orbs: 5, 7 and 13, and 6 in the
tunnel, at any height. Grass grows in clumps on the rock, the Crawler starts on top of the tower, and the picture is
25 m wide at the start, not 8 as elsewhere. A level's file after it practises there instead:
`assets/levels/demos/mechanics-room.json` has a narrow corridor, a slanted wall, a low ceiling and a ledge higher than
she can jump.

| Key | What it does |
| --- | --- |
| N | one enemy more, held on as many as one likes; the buttons beside it add 10 or 100 at once |
| T | one enemy, five, or every room full where the level says of how many; each time somewhere else, high or low |
| H | how a swing aims: the zone it hits in, the three ways with their angles and reach, and by each enemy its angle and distance |
| P | the sliders along the bottom of the picture, hidden at the start: the strike's ways, times and zone, how fast a struck enemy flies off and comes back from a wall, and how often they divide |
| Backspace | everybody back at the start, the enemies whole |
| G | full speed, a half, a quarter, a tenth: only for looking, the results stay the same |
| L | the batter drawn by the layered animation, as at the start, or by the earlier one (in every level); she plays the same |
| click | she starts there, and the enemies hang in that room |

Beside the default movement (below) the game follows the file `play-tuning.json` in the current folder, or the one
given with `--tuning`; whichever was written last is in force. Start
Puppetworks in the same folder, tick "save every change" under "Settings for the game" on its Course page, and its
sliders of the wall jump, the swing and the flight act in the game at once (`play/tuningFile.hpp`). In the same way
it follows `play-animation.json`, or the file given with `--animation`, which the page's "Layered animation" writes
(`prkos/motion/layers/animation.hpp`). F3 shows the keys as buttons to click in the corner of the picture, with
"as before" and "save" for the sliders; P shows the sliders.

While the aim is shown (H) a green ring marks the enemy a struck one would be sent at, a yellow one those that lie by a
way without being the one, and a grey one the others.

The sliders act at once, under the pointer as it drags them. "Orbs per room" is the number of the room she is in: it
is filled anew with so many, and never has more. In a level that gives its rooms no numbers it is the most any of them
holds, saved with the rest; the numbers of a level's rooms and tunnels are saved in Foundry ("Orbs per room" of a chosen one). "Orb speed" is how fast a struck enemy flies off, times
her running speed, "Bounce speed" what it keeps of that at a wall. While she runs, jumps or falls, up and down send it
upright and it takes her own speed sideways, so that it stays above or below her: "Her speed" is how much of it.
"Standing aim" is the angle while she stands or walks, "Auto aim" how many degrees beside its way another is gone for,
"Air auto aim" the same for up and down in the air. "Recoil" is how much of an orb's
change of speed pushes her back as she hits it. "H" is her height, and the times count from the press ("Get
ready") or from when she is ready. "as before" in the corner undoes what they did, and "save" writes it with all other
play tunings to `play-tuning.json`, or the file given with `--tuning`.

Right-click to scatter about 175 glowing fragments in two sizes. Each draws its own fading
trail through the bounce. Larger pieces light the fog and can shed smaller sparks on impact.
The two bursts of rays stop at solid surfaces. The pressure front expands with the shockwave and
the blue light on the level and in the fog fades over 1.45 seconds. Aim at the floor or
the underside of a platform to watch the bounce. If the click is just inside a surface,
the game searches up to half a metre along the axes for open space. Deeper clicks are ignored.
Manual explosions are visual effects only. They leave the character controls and game physics alone.

Use `--explode X Y` for one at startup. Coordinates are level metres. The option can be repeated, on any
level.
To see only the explosions' light sources in the hall, run

```sh
build/release/bin/seed-and-sprocket --lantern-hall --no-lamps --focus 24 -1.6 10 --explode 21.8 -.9 --explode 26.2 -.9
```

For repeatable comparisons use `--without quality`. Compare `--shadow-detail half` with
`--focus-shadows`, which keeps full lamp shadow sampling near the controlled character and across
depth edges, then blends to one sample per 2×2 block between 2.2 and 2.75 m. Run with
`--no-fog-shadows` for the F6 comparison from launch. `--adaptive-smoke` reduces flow sampling
for faint distant smoke, preserving the central six metres and active plumes.

## Aether in play

World particles use the same 2 cm collision grid as the characters, including walls, floors,
ceilings and openings. Sparks and debris bounce. Plasma embers and smoke particles expire on contact.
Smoke transport uses its own obstacle mask. Changing zoom, fog density or fog shadows leaves
particle collisions active. For scripted tests, `--frames` with `--explode` reports total contacts,
remaining particles and live effect instances when the run ends.

The game loads the effect library and decodes the hit and burst sprite sheets while preparing
each world. Seeds that are hit produce sparks and seed bursts use `furnace-burst`. Gameplay owns the events
and time. Pausing the session freezes its effects.
The [optional ATLAS panels](../atlas/README.md) keep their own preview instances and budgets.

```sh
build/release/bin/seed-and-sprocket --meadow-lab --fog .19 --aether-shadows auto
build/atlas/bin/seed-and-sprocket --atlas panels --fog .22 --aether-shadows rhrc
```

`--fog D` selects uniform density from 0 to 3, overriding the level gradient. `--aether-shadows`
accepts `auto` (default), `rhrc` and `local`. Local rays support up to four compatible disc lamps.
More lights, line sources and luminous particles use R-HRC. The selection applies to fog lighting.
`--fog-edges adaptive` (default) keeps detailed terrain and building cover near the edges.
Use `native` for a dense comparison, `sdf` for a quarter-resolution distance field or `low`
for clipping on the optical grid. This setting leaves the lighting and simulation grids alone.
All lamps in range light surfaces, including tagged effect lights. Four receive detailed surface
shadows and the rest use tiled lighting. Aether takes every lamp in the simulation window,
regardless of player position, surface reach or surface shadow assignment. Each lamp contributes
at full strength on screen and fades in the outer half of the off-screen margin. The fog controls
preserve the authored vertical profile. The HUD shows the density at the level's reference height.
`--no-aether` disables level fog and gameplay effects. `--no-lamps` removes scene lanterns.

The optional [level record](../prkosEngine/level/README.md#atmosphere) sets colour, density, wind and
lamps. Placed lamps replace automatic posts. The batter keeps both eye beams.
With no fog, smoke or effects the game skips optical rendering. SOKRAT can reduce resolution and
transfer quality in interactive foggy levels down to step 5 (96 cells on the long axis), keeping the
lights on.
In ATLAS, **Quality** shows the method that actually ran.

Particles, rays and the fog image are drawn at the window's resolution at every quality. Smoke and flow
are sized from a 512-pixel reference before profile scaling, and the light grid has its own limit. At 48 m
of visible width the game caps the simulation reference at 384 pixels and the light grid at 128 cells per
axis. These caps release below 40 m to avoid switching back and forth near the threshold. Lower quality
limits still apply to both.
ATLAS can override the game defaults for comparisons.
On a sustained slowdown the governor can lower surface shadows, then try cheaper smoke and
decorative particles before reducing the light grid at step 3. The first smoke trial has its
own cooldown. At light limits of 160 or below, R-HRC can reproject a previous sample for small
changes. A camera cut, grid change or explosion resets that history.

## Layout

```
seedAndSprocket/
  app/main.cpp        options, error reporting, exit codes (0 ok, 1 runtime error, 2 wrong usage)
  game/options.*      the command line
  game/plants.*       the level's plants: prepared beside the loading, brushed by the characters, drawn
  game/grassLab.*     the Grass Lab: its keys, edits, checkpoints and scripted tests
  game/probe.*        the numbers of every frame of a bounded run, as a table
  game/playLog.*      how play stood after every frame, to compare two runs
  game/frameRate.*    the frame rate in the corner
  game/world.*        a loaded level: document → terrain → buildings → drawable scene
  game/dayCycle.*     the day passing: sunlight and moonlight, the hour of the backdrop
  game/lanterns.*     the lamps: lanterns hung along the ground, the batter's eye beams, their glow
  game/batTrail.*     the glowing ribbon a swing leaves in the air, and its light
  game/launchTrail.*  the way a struck enemy has flown, given to its streak effect
  game/enemyEffects.* the effects that draw the enemies and their end
  game/notice.*       a few words over the picture for a moment: a room is clean
  game/fileWatch.*    tunings that are read again whenever their file changes
  game/aimDrawing.*   how a swing aims, drawn over the picture (with --practice)
  game/sliderDrawing.* the sliders along the bottom of the picture (with --practice)
  game/cornerDrawing.*  the text and the buttons in the corner
  game/loadingScreen.* the bar while a level loads
  game/quality.*      how finely the rock and the shadows are drawn, by how long the frames take
  game/glow.*         a round patch of light drawn on the SDL renderer (a lamp's glow)
  game/game.*         window, renderer, input, the play session, the frame loop
  play/               the play rules, headless: batters, Crawlers, seeds, hits, the batting help,
                      the session that steps them (see play/README.md)
  practice/           what --practice adds: any number of enemies, slow motion, the strike's numbers (headless)
  enemies/            what floats about a level and what a bat does to it (headless, see enemies/README.md)
  puppetMaster/       what characters can do: measured on the play rules, or read off their tunings
                      (headless, not in the game; see puppetMaster/README.md)
  arena/              a level's ground as the arena a session plays in, and where characters start (headless,
                      see arena/README.md)
  director/           the camera: framing play, flown by the player, or led by a staged shot (headless, see
                      director/README.md)
  view/               the progress of loading; panels over the picture; the marks at an enemy in reach and the one it would run into
                      (headless, see view/README.md)
  stage/              a session shown with the renderer: skins on the GPU, the session as lit model
                      instances (see stage/README.md)
  tests/              game.play.* - the play rules against the prototype's recorded runs and their own rules;
                      game.camera.*, game.director.* - the camera; game.launch-sketch; game.arena.* - the level's ground as the arena;
                      field.hpp: the course and the session such a test begins with
```

`play/`, `arena/`, `director/` and `view/` are libraries of their own (`seedAndSprocket::play`, `::arena`,
`::director`, `::view`) so that
the game, tools and tests can run the same rules; they may use the engine but not SDL or drawing. `stage/` may
draw and is shared by the game and Puppetworks, so that both show a session the same way. `game/` may use
all of them (the layering check, `tools/checkLayers.py`, holds them).

## The frame loop

```
every frame:
    read input
    run the play session for the frame's time    (it steps its own fixed steps of 1/120 s)
    while enough real time has accumulated:      simulate one fixed step of 1/120 s (the camera)
    draw, interpolating between the last two simulated states
```

The simulation always advances in equal steps, so the game behaves the same at 30, 60 or 144
frames per second and can be replayed exactly. Drawing never changes game state. There is no vertical
sync: play shows at most 120 frames a second, a measurement (`--frames`) as many as it can.

Loading generates the level once: the terrain first (its rock is the ground the buildings are set
into), then the buildings, cast as Foundry casts them (`prkos::castBuildings`). The
buildings set into the rock take it away where characters meet it (`prkos::BuiltGround`), and are drawn as
Foundry draws them (`prkos::paint::prepareBuildingScene`): in their material, with the rock cut round them and
the traces they leave on it, in the light of the day and the lamps. Their supports are for the eye only:
characters pass them. Drawing does not block the window: the terrain is painted in tiles on
worker threads. Loading ends once all of the rock is painted coarsely (`prkos::paint::TerrainPolicy`), so
detail that is late in play shows as coarse rock and never as a hole. With `--frames`, frames shown before that moment are not
counted, so timings and captures always describe the finished picture.

## Where new code goes

- Rules of play — characters, what they throw and hit, scoring — go into `play/`, headless and
  deterministic, with a test in `tests/`. Their tunings are plain structs with defaults and slider
  tables, so tools can edit them.
- What only the running game needs — the window, drawing play's state, menus, progression — goes
  into `game/`.
- Anything a different game would need too (collision queries, animation playback, audio, input
  mapping) goes into the engine, in the layer it belongs to. See
  [docs/ARCHITECTURE.md](../docs/ARCHITECTURE.md).
- Nothing here generates level content and nothing here knows about Foundry.

## Nursery / Meadow Lab

Run `build/release/bin/seed-and-sprocket --meadow-lab` to start among the daisies and walk right.
On a slower GPU add `--no-lamps` to see the planting in sunlight alone.
The [level](../assets/levels/examples/nursery_meadow_lab.json) uses the normal game controls.
The four stretches follow the arc of the walk. Low grass and daisies give way to poppies
at 7 m, a rocky opening at 15 m, and a mixed planting dominated by irises at 21 m.
Tall blooms stand behind the actors. Shorter flowers appear in front of their feet, under
the nearest grass. The level seed changes both the planting and its palette.

To compare the same planting at several scales, use a fixed camera.

```sh
build/release/bin/seed-and-sprocket --meadow-lab --focus 10 -0.75 3
build/release/bin/seed-and-sprocket --meadow-lab --spawn 10 -1 --crawler-spawn 12.8 -1 --focus 11 -0.75 8
build/release/bin/seed-and-sprocket --meadow-lab --focus 22 -0.75 16
build/release/bin/seed-and-sprocket --meadow-lab --focus 15 -0.75 30
```

## Nursery / Grass Lab

```sh
build/release/bin/seed-and-sprocket --grass-lab
build/release/bin/seed-and-sprocket --grass-100m
build/release/bin/seed-and-sprocket --grass-test walk --no-lamps --hidden --size 960 540
```

The two development maps use the regular level loader and controls. Follow the main walk from
1.5 m to 118 m. The two higher platforms belong to separate owners. **F1** toggles the lab
overlay. **1–9** move the controlled character to a zone. **F2** cycles the bridge through
join, cut and reset, **0** resets it, and **F4** switches the dense planting to small patches.
**F5** saves the batter checkpoint, bridge, density state and mask hashes to
`grass-lab.checkpoint` in the working directory. **F9** verifies and restores it.
**F6** switches between the original and the flat 100 m control by reopening the level.
**F7** toggles patch grass, **F8** hides or reveals the tall blades over the ground cover,
**F10** toggles wind, **F11** cycles Auto and LOD 0–3,
**F12** page seams, **M** the coverage mask and **N** wireframe.

Standing in a grass patch parts the crowns on the character plane. Running bends
them along the direction of travel. The effect fades over 0.60 seconds when the
character leaves or jumps clear. Press **F10** to inspect contact without wind.
The batter and Crawler both use this visual effect in ordinary levels. It leaves
collision, the painted mask and the saved level untouched.

Use `--grass-mode joined|cut|fragments|mask|wire|seams` for captures. For example, run
`build/release/bin/seed-and-sprocket --grass-lab --grass-mode joined --focus 17 0 8 --no-lamps --hidden --frames 45 --capture bridge.png`.
The capture freezes wind at two seconds. A timed run uses `--grass-test normal|dense|stress|seam|edit`,
a five-second warmup and three blocks of 600 frames. Choose one `--grass-mode` per run from
`off`, `base`, `one`, `two`, `wind` and `close`. Timed routes omit decorative flowers.
Rows beginning with `GRASS,` report CPU recording and frame time in milliseconds, edit delays,
geometry, draw and memory counters. The separate `walk` test uses movement inputs in both
directions and checks a checkpoint after the return.

Regenerate both level files from [the recipe](tests/grassLab.cpp) with
`build/release/bin/grass_lab_levels assets/levels/examples`. This replaces those two files.

## Occlusion diagnostics

Building occlusion starts off. Compare `--occlusion off`, `--occlusion observe` (decisions only)
and `--occlusion on`. The separate `--occlusion adaptive` mode skips 29 frames after 60 consecutive
misses and retries until a range can be hidden or a new mesh arrives. F10 immediately restores the original submission. Use `--occ-grid 96`,
`--occ-grid 128` or `--occ-grid 160` and optionally `--occ-4m` to change the grouping.

```sh
build/release/bin/seed-and-sprocket assets/levels/examples/windows.json --demo --hidden \
  --focus 45 -4 28 --frames 610 --probe /tmp/windows.csv --occlusion observe
```

With a bounded probe, `PRKOS_PROBE_WARMUP=5` warms up the view for five seconds before simulation.
`--sweep` moves the focal point and changes its width over 30 positions. For correctness runs only,
`--probe-images DIR` writes numbered images in an existing empty directory. Probe frame times are CPU
measurements. Device timings require an external GPU profiler. The CSV counts painter commands and
vertices, including auxiliary work. Building picture and shadow triangles are reported separately.

### Six-layer Meadow in Grass Lab

```sh
build/release/bin/seed-and-sprocket --grass-lab --meadow-style bujna
build/release/bin/seed-and-sprocket --grass-100m --meadow-style divlja
build/release/bin/seed-and-sprocket --meadow-style pitoma --meadow-cross --focus 4 -.6 8
```

The same 120 m level keeps the original walk and its nine zones. The first zone
uses a new distribution. The bridge, rings and seam keep their deliberate holes.
The side-by-side studies use Pitoma, Bujna and Divlja. The last zone uses Pitoma.
Plain `--grass-lab` selects the legacy recipe. The separate 30 m garden remains
available as `--meadow-lab`.

Press **H** to switch profiles and **G** to isolate successive layers. Both
reload the recipe, including its initial bridge. Use **I** for contact,
**U** for shadow reception, **P** for depth groups, **O** for the diagnostic
occlusion modes and **F1** for counters. F10 always disables occlusion. It
also toggles wind in Grass Lab. Checkpoints for Meadow use the profile name.

Use `--meadow-layers 111111` to choose ground, short grass, edge, tall grass,
rosettes and flowers in that order. Use `--grass-lod 0` through `3` to force
detail. The automatic profile starts at LOD 1. Additional switches include
`--no-meadow-contact`, `--no-meadow-wind`, `--meadow-single` and
`--meadow-shadow off|vertex|fragment`. The crossing demo drives both actors.
In `--grass-mode reveal --focus 17 -.5 8` a development plate in the final
compositor covers the bridge while the planting changes. It never writes to
the building occlusion mask.
