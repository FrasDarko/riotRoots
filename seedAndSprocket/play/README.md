# seedAndSprocket/play — the game's play rules

The batting game of Seed & Sprocket, headless: batters with bats, Crawlers that pitch seeds, the
seeds' flight, the hits, and the help that times and aims a swing at a seed in reach. It came from
the animation prototype (playerMagic, `src/playground.js` at b108712: THE BALL and THE CRAWLER).
The reference tests replay the recorded swings with the prototype's tuning. The game
(`game/`), Puppetworks and the tests drive it and draw what it says.

Game units: 1 unit = 4 cm, x right, y down, 25 units a metre. The fixed step is 1/120 s.

## Parts

| Header | What it is |
| --- | --- |
| `session.hpp` | `Session`: a course, any number of batters and Crawlers, the seeds and the hits, stepped frame by frame from control sources; exact replay, slow motion |
| `course.hpp` | `Course` (polygons, size, spawns) to and from JSON; `CourseMap` rasterises it into the `Arena` a session plays in |
| `batter.hpp` | `Batter`: her body (prkos::platformer), her animation (prkos::animator), her swing's input and her batting help |
| `basePose.hpp` | `BasePose`: a second run of the generators for the layered animation, which knows what is drawn and has no say in how she moves |
| `passing.hpp` | `PassingDepth`: the eased move toward or away from the camera when characters overlap |
| `crawlerBot.hpp` | `CrawlerBot`: the Crawler (prkos::crawler) steered like a character, and its pitch (`aimThrow`) |
| `seeds.hpp` | `SeedKind` (data), `SeedBehaviours` (code by name), `Seeds` (the flying, landing, resting and going) |
| `strikeClock.hpp` | `StrikeClock`: a swing's times in fixed steps, the side it keeps, which way it aims; `SwingSettings` |
| `strikes.hpp` | What a swing hits: the `Strikeable` things in the zone about her box, and the seeds the barrel meets |
| `barrelSweep.hpp` | The barrel's way between two moments of a strike (prkos::strike) |
| `flight.hpp` | `FlightTuning`: how a thing sent off flies |
| `division.hpp` | `DivisionTuning`: how often enemies divide, how many a room holds, how the two part |
| `shot.hpp` | The shot: its levels, its way and speed off the bat, the timing's levels and their windows |
| `battingHelp.hpp` | The look-ahead, the meet (where and when the swing meets a seed) and the prediction of a release now |
| `controls.hpp` | The game's actions and bindings (prkos::input), who drives which character, and what writes a character's commands (`CommandSource`) |
| `playState.hpp` | The state of play and its events as numbers, and a digest of them, to compare two runs bit for bit |
| `events.hpp` | What happened in a frame, for sound, effects and scores |
| `sliders.hpp` | Slider and toggle metadata of the tunings, grouped like the prototype's panels |
| `tuningFile.hpp` | What differs from the build's tunings, to and from a JSON file of a version of its own |
| `defaultMovement.hpp` | The movement the programs start with, `assets/movement`: read, and exported with the former one kept |

## A session

```cpp
using namespace seedAndSprocket::play;
const CourseMap map(loadCourse("assets/courses/test-level.json"));
const Arena arena = map.arena();                 // the session borrows it, the tuning and the kinds
const SeedBehaviours behaviours;
const SeedKinds kinds = loadSeedKinds("assets/seeds/kinds.json", behaviours);
SessionTuning tuning;                            // every number, with defaults; sliders in each header
Session session(arena, tuning, kinds, behaviours, {.batters = 2, .crawlers = 2, .sources = 2});

prkos::input::Controls keyboard(session.actions().set), pad(session.actions().set);
keyboard.bindings = defaultBindings(session.actions(), 0);
pad.bindings = defaultBindings(session.actions(), 1);

// every frame
const std::array sources{keyboard.update(devices), pad.update(devices)};
session.step(frameSeconds, sources);
for (const PlayEvent& e : session.events()) { /* sounds, effects, scores */ }
// draw: session.batter(i).frame (her pose), session.crawler(i).drawnPose(), each seed's drawnPosition and
// path, session.batter(i).help.prediction (where a release now would send a seed)
```

Each frame starts with input events such as switching characters, respawning and throwing.
Batters, Crawlers and seeds advance on the same fixed clock. The camera and skins interpolate
between the last two ticks. Throws use the simulated pose. The Crawler follows the batter's
speed curves on clear surfaces, with its own speed and mass settings. The same run speed
applies on the floor, up a wall and across a ceiling. Corners and gaps require shorter
steps and time for the claws to exchange support. The tests `game.play.pace`
and `game.play.crawler` compare the motion at different frame rates. The bat and what it meets are worked out once a frame, so a hit differs a little
with it: in that test a batted seed comes to rest 0.4 m elsewhere at 60 frames a second than at 120, and 2.9 m at
30. A frame plays `Session::longestFrame` at most; what a longer one takes is lost, not made up for. `timeScale` slows it down; `recording` and `replay` repeat it
exactly.

On overlap, a driven character steps 0.46 m toward the camera and an idle partner steps
the same distance away. The batter plants her leading foot before the other follows.
The Crawler steps in diagonal pairs. Switching between them on the ground starts a short
sideways hop with both knees tucked. The pair trades depth during the jump and stays
separated until landing. An existing jump continues uninterrupted. Under a low ceiling
both characters sidestep instead.

The batter can catch a platform edge on descent by holding toward it. The controller checks the route
and advances the pull-up on the fixed clock. Holding down, swinging and the sideways hop prevent a catch.
Before she moves across the edge, down or away releases her and jump pushes her off like a wall jump.
The test `game.layered.ledges` covers both sides, clearance, contact and letting go.

`battingSwing()` sets the batter's forward reach and barrel angle. The strike planner, the
hands and the seed collision test all use those keys, including during assisted swings.

A swing runs on a clock of fixed steps (`strikeClock.hpp`). She gets ready for 100 ms after the press and
the bat arrives 70 ms later, on the ground, in the air, on a wall or in a roll. The swing holds her facing
and can release a ledge before she moves over it. The bat follows the clock and never waits for a seed.
Each press gives one swing.

The strike zone around the middle of her box (`strikes.hpp`) determines what she hits on each fixed step.
One swing sends off the nearest thing in front of her. The swing reads up and down at contact.
While she stands or walks, and on a wall, these keys send it 60 degrees up or down ahead of her.
While she runs, jumps or falls they send it upright, and it takes her own speed sideways: it stays above or below her
as she goes on, and comes back to her. Another thing is gone for within 15 degrees of the way, up and down in the air
within 5.

A hit pushes her back as if the two had run into each other (`SwingSettings::recoil`): her speed changes by 15 % of
what the thing's does, the other way, so one that flew at her pushes harder. On the ground and on a wall only the part
along the ground counts. A jump keeps its curve and flies it that much faster or slower. Her own movement takes over
at once: she stops 8 cm back, or is at a run again. A swing that hits nothing never moves her.

The running gait sets the footprints from distance travelled, from the first lift of the bat through recovery
(`carriedSteps.cpp`). The supporting boot pivots about its toe until push-off. Braking finishes the last step before
settling into idle.
After a standing hit the rear boot steps back into place first, followed by the lead boot.

## Adding things

- **A seed kind.** Data only: add it to `assets/seeds/kinds.json` (size, gravity, bounce, drag, the
  bat's efficiency, spin, how long it lies and lives) and name its behaviours — struck: `launch`,
  `burst`; landed: `bounce`, `stick`; at rest: `expire`, `stay`. A Crawler throws the kind
  `ThrowTuning::kind` names; a course places seeds of any kind (`Spawns::seeds`). A new behaviour is
  a function registered by name (`SeedBehaviours::addStruck`, `addLanded`, `addResting`) before the
  kinds are loaded.
- **Something else the bat hits.** `session.strikeables().add({.position = p, .radius = r})`; move it with `move`,
  in `Session::eachStep` if it flies. A hit is a `ThingStruck` event with the way it goes; the seeds are not
  involved.
- **A player.** `addBatter()` and/or `addCrawler()`, then `controls().assign(source, {...})` and one
  more `ActionFrame` in `step`'s sources. Nothing reads keys: a source is any `prkos::input` frame (a
  keyboard, a pad, a network peer, a script).
- **A program instead of a player.** `commandBy(character, CommandSource::PuppetMaster, writer)`: the
  writer is asked once every fixed step, before anyone moves, and answers with the buttons a player would
  press; the rules move the character. One source commands a character at a time, what the former had
  pressed is forgotten at a change, and a player who switches to the character takes it over.
  `CommandSource::Test` is for measurements and tests, in a session made with `SessionSetup::experiment`.
- **A tunable.** A member with its default and a comment in the tuning struct, and a row in its
  slider table (key, label, range, step, unit), so Puppetworks shows it.

## Tests

`ctest -R game.play` — `game.play.reference.*` replay runs recorded from the prototype
(`tests/fixtures/play-*.json`); the other `game.play.*` check the library's own rules (players
driving only their own characters, replay, seed kinds, strikeable things, courses, the presets,
controls). The preset courses in `assets/courses` are the prototype's four levels and `movement-level`, drawn
for slopes.
