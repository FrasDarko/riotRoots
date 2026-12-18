# Seed & Sprocket

The game. It is built on [Prkos Engine](../prkosEngine/) and plays levels saved by
[Foundry](../foundry/); it contains only what is specific to *this* game.

```sh
build/release/bin/seed-and-sprocket                                          # the example level (assets/levels/examples/rock-gallery.json)
build/release/bin/seed-and-sprocket path/to/level.json                       # any level saved from Foundry
build/release/bin/seed-and-sprocket --frames 600                             # run 600 frames, print frame timings, exit
build/release/bin/seed-and-sprocket --frames 60 --capture shot.png --hidden  # save a picture, no window
build/release/bin/seed-and-sprocket --detail half                            # paint the rock and room surfaces at half the screen's resolution
build/release/bin/seed-and-sprocket --focus 22 42 16                         # open on the point (22, 42), showing 16 m across
```

Arrows or WASD move the camera, the mouse wheel or Q / E zoom, F frames the level, Esc quits.

## Layout

```
seedAndSprocket/
  app/main.cpp        options, error reporting, exit codes (0 ok, 1 runtime error, 2 wrong usage)
  game/options.*      the command line
  game/world.*        a loaded level: document → terrain → structures → drawable scene
  game/freeCamera.hpp camera movement with interpolation between simulation steps
  game/game.*         window, renderer, the frame loop
  play/               the play rules, headless: batters, Crawlers, seeds, hits, the batting help,
                      the session that steps them (see play/README.md)
  tests/              game.play.* - the play rules against the prototype's recorded runs and their own rules
```

`play/` is a library of its own (`seedAndSprocket::play`) so that the game, tools and tests can run
the same rules; it may use the engine but not SDL or drawing, and `game/` may use it (the layering
check, `tools/checkLayers.py`, holds both).

## The frame loop

```
every frame:
    read input
    while enough real time has accumulated:      simulate one fixed step of 1/120 s
    draw, interpolating between the last two simulated states
```

The simulation always advances in equal steps, so the game behaves the same at 30, 60 or 144
frames per second and can be replayed exactly. Drawing never changes game state.

Loading generates the level once: the terrain first (its rock is the ground the structures stand
on), then the structures. Drawing does not block the window: the terrain is painted in tiles on
worker threads and materials load in the background; each appears when it is ready. With `--frames`, frames shown before that moment are not counted, so timings
and captures always describe the finished picture.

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
