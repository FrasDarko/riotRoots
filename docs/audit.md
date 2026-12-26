# Audit before the layered character

How movement, the strike, the enemies and the batter's animation worked at 3ca40b2 (branch `prototype`), and what
was decided where the build order (`PRKOS_BUILD.md`) and the code disagreed. H = 1.76 m = 44 units (1 unit = 4 cm).
The fixed step is 1/120 s everywhere.

## Mechanics

| What | Was | Where | Build order |
| --- | --- | --- | --- |
| Run, walk | 9.6 and 1.4 m/s | `platformer/params.hpp` | stays |
| Gravity, longest fall | 88 m/s², 44 m/s | same | stays |
| Jump, double jump | height curves, about 2 H and 0.7 H more | `platformer/jumpCurve.cpp` | stays |
| Jump asked for early / late | 120 ms / 90 ms | `Params::jumpBufferSeconds`, `coyoteSeconds` | 100 ms / 100 ms, but only for walls: see decisions |
| Wall found | on touch, one probe over the box's side | `platformer/ground.cpp` `wallAt` | within 0.2 H, 0.3 H to 0.7 H above the feet, normal within 25° of vertical |
| Wall jump | 9.2 m/s away, 25.6 m/s up, ballistic | `step.cpp` `startJump` | speeds stay |
| Late wall jump | 80 ms | `wallCoyoteSeconds` | 100 ms |
| Input after a wall jump | ignored for 140 ms | `inputLockSeconds` | only input back to the wall, weakened for 150 ms |
| Repeated wall jumps | always full height | - | 100, 75, 50 % on one side |
| Wall slide | falling and pressed against the wall, 3.6 m/s | `verticalSpeed` | stays |
| Strike | 140 ms load, then a strike of about 100 ms, up to 450 ms of waiting for a seed; stepped per drawn frame | `biped/swing.cpp`, `play/session.cpp` | fixed: contact 70 ms after she got ready, which takes 100 ms from the press |
| Hit test | seeds: the planned barrel (not the drawn bat); enemies: a circle of 2 m before her, all of them | `play/strikes.cpp` | a zone fixed to the box, one enemy |
| Aim | up and down keys, read when the strike starts | `strikeKeyAimDeg` | read at contact, ±40° |
| Auto aim | the nearest orb within 10 m, any way before her | `wayToAnother` | within 10° of the chosen way and 8 H |
| Running strike | a crossover step or, every second time, a hop of 44 cm | `play/runningSwing.cpp`, `Batter::fixedStep` | a strike never moves her: the hop goes |
| Enemy in flight | 45 m/s, gravity 3 m/s², 85 % kept per bounce, bounces drawn by chance (80 %, at most 4) | `enemies/pollenOrb.hpp` | 21.1 m/s, straight, 95 %, always 6 |
| Enemy hits enemy | angles of the law of momentum, both at full speed | `enemies/enemies.cpp` `fly` | target takes the flyer's way (default); the law of momentum can be chosen |
| How an enemy ends | explodes on the level, back at its home after 8 s | `PollenOrb::metLevel` | the same end, called dissolving in the order |

- Flight is stepped by `prkos::schrodinger::Stepper`, which sweeps a disc, so nothing tunnels. Its normals come from
  the 2 cm collision bitmap at the point of contact and follow every step of it.
- `Strikeables` is how play knows enemies; `Enemies` ran once a drawn frame, after the session.

## Animation

1. **Path.** `Session::animateBatter` (per drawn frame, between the last two fixed steps) → `BipedAnimator::update`:
   `yawAndSpeed` → `handOvers` (which generator) → `generate` → `saneOrAfresh` → `layers` (salto carry, grip, blend of the
   upper body, turn's lead, bat kept clear, fingers) → `applyStyle` → `overlays` (swing, look) → `biped::solve`; then
   `Batter::poseForPlay` (turn before a running strike, stepping round another character) → `stage::Cast` → skin palettes.
2. **Drivers.** Idle: time. Run and walk: distance (`biped/gait.cpp`). Turn: a yaw spring on facing. Brake and landing:
   absorption curves by time. Crouch: a spring on the physics' crouch. Climb: the body's own phase. Slide: contact.
   Wall slide: contact and time. Salto and cartwheel: their own clocks from predicted flight time. Onto a wall:
   the time until she is there. Roll: distance and time. Swing: its own clock.
3. **Rig.** `prkos::rig` / `biped::Body`: 22 bones (pelvis, three spine, neck, head, and on each side clavicle, upper arm,
   forearm, hand, thigh, shank, foot, toes), joints as `[a, b, t]` degrees or quaternions, bone frames with y up at rest. A
   skinned mesh. The bat is an attachment of the right hand; its axis may turn in the fingers
   (`Pose::attachmentDirection`). Hair is a bend value and spring bones of the skin, driven by the head's motion.
4. **Axes.** x along the level, y down, z away from the viewer; the gameplay plane is z = 0, its normal z. The model is y
   up and faces +x (yaw 0); yaw -180 faces -x, -90 the viewer.
5. **Steps.** The session steps at 1/120 s; drawing interpolates between the last two.
6. **The strike and the bat.** Hits never read the drawn bat. Seeds read the plan of the swing, enemies a distance.
7. **Shared with the Crawler.** `Params` and the model (gravity, falling, jump curves) are read by its driver;
   its poses, animation and skin are its own.
8. **Puppetworks** edits courses, the tunings of movement, swing, seeds and Crawler (`SharedTuning`), and poses of single
   joints on the Rig page. It runs the game's own session. It writes only courses and movement profiles: no tuning or
   pose had a file format. It assumes that the swing has a load, a strike and a finish (`swingMarks`, `playInfo`).
9. **Who reads poses:** `stage/cast`, `game/batTrail` (the bat's tip), `game/lanterns` (the head), `game/launchTrail` (the
   enemy only), `play/passing`, `play/battingHelp`, `play/playState`, Puppetworks' overlays. Nothing in saves.

## Where the order and the code disagree

| Disagreement | Decision |
| --- | --- |
| Jump timing is 120 / 90 ms, the order says 100 / 100 | Current jump timing wins on the ground. The order's 100 ms apply to walls |
| W and up jump | The owner's answer: they only aim. The Crawler keeps them |
| A held strike key kept the bat back | The owner's answer: a strike is a press; holding the key does nothing more |
| The order turns her over in a jump at a run | The owner's answer: an ordinary jump keeps her upright, and so does one off a wall (a cat leap); the second jump and the aerial turn her |
| Seeds waited for the bat | The owner's answer: the same fixed timing for all |
| Collisions of enemies | The owner's answer: changeable in Puppetworks, the order's rule by default |
| `AGENTS.md`: no parallel old and new code | The order wins for the animation: the earlier path stays behind a switch until the owner removes it |
| `AGENTS.md`: no reports in the repository | This file is asked for by the order |
| The order's tick has the enemies inside the fixed step | `Session::eachStep` steps what lives with it inside every fixed step |
| 70 ms is 8.4 steps | Counted from when she is ready (12 steps after the press) contact is on step 8 (66.7 ms), the window on steps 6 to 15, a new press is remembered from step 20, the swing ends on step 33 |
