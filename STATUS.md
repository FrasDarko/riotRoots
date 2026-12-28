# Status

One page: what works, what is in progress, what is missing. Update it when that changes.

## Works

- Seed & Sprocket runs Aether in both builds. Seeds that are hit make sparks and bursts use the furnace effect.
  Lantern Hall is generated (`prkosEngine/procgen/warren`): 270 rooms in six houses over a canyon and
  five buried under them, over 540 m, joined by doors, hatches, shared corners, ramps, bridges and
  tunnels. The light of the night shines through the rear windows on rooms and characters alike, a little of it from
  the front; the rest comes from the batter's eyes and the lights that rules hang in the rooms
  (`prkosEngine/procgen/interiors`, `assets/lighting/default.json`): strips above the ground, dim guides under
  it, spotlights over the roof windows of greenhouses and in rooms marked as power plants. These lights have no
  fixtures, no states and no editor in Foundry. A ring of the
  explosion's shards marks an orb in reach, and ways of them lead to the orbs it would run into, ringed too: one for
  each aim (ahead, up, down), the one held now standing out.
  Right-click in the hall or scripted demo for plasma. Use `--explode X Y` for repeatable placement. Its
  pressure front follows the characters’ collision bitmap. Plasma shards leave trails through bounces and shed sparks
  on impact. Optical flashes appear over the scenery.
  Particles, rays and fog are drawn at the window's resolution; only light, shadows and smoke are coarser.
  Pollen orbs float in the hall (`seedAndSprocket/enemies`): a swing launches the nearest one in the zone before
  her, straight ahead or, with the up or down key, 60° up or down (while she runs, jumps or falls upright, with her own speed sideways, so that it stays above or below her), and at another orb that stands near that way. They explode in their own colour and rainbow shards. A struck one leaves a glowing streak that lights its way. Those in the
  picture and in her room come slowly to the batter. A struck orb flies straight at 2.2 times her
  running speed and is mirrored by the level 5 times before it bursts. Hit again
  in flight it is faster each time. One that runs into a standing one sends it off its own way; the physics is the engine's module `prkos::schrodinger`. They are the
  module's first enemy and do no harm yet. They multiply only by division, stay in their room, doors or not, and a
  room in which none floats any more is clean.
  She gets ready for 100 ms and the bat hits 70 ms after that, in every state; a hit pushes her back a little (15 % of the orb's speed), a swing that hits nothing does not; a press is one strike, however long
  the key is held. The swing leaves a glowing ribbon.
  The camera is led by `seedAndSprocket/director`: the ground lies low in the picture, the view goes ahead of a run,
  stays level in a jump, is at a landing before she is, and widens a little at full speed. Its numbers are
  in `assets/director/active-gameplay.json`, read again while the game runs. Directed scenes have a place in it
  (`Shot`), but there are none yet.
  `--practice` opens three rooms full of orbs to practise in; its tunings follow Puppetworks while it runs, and sliders along the
  bottom change the strike and a struck orb's speed.
  Game, Puppetworks and Foundry start with the default movement, `assets/movement`, which Puppetworks exports with one
  button; the former one is kept there in `backups`.
  She runs over any slope up to 70 degrees without a stop: as fast as on the level up to 25 degrees, evenly slower
  to 7 m/s up the steepest, with feet and hands that do not slide on it; down one from 35 degrees on she slides or
  rolls. The slope is the average over 80 cm either way, so rough rock is no hindrance. "Movement level" on
  Puppetworks' Course page has slopes, bends, steps, edges and walls to try it on.
  If a jump falls short, keep moving toward the platform. She catches a reachable edge and pulls herself up
  if she has room to stand. Release the direction to finish in place. Before her weight goes over the edge,
  press down or away to let go, or jump to push off. Holding down skips the catch.
  The batter uses the engine's layered animation (`prkos::layers`). The visual layers sample the movement
  between pictures. She balances with outstretched arms in flight, tucks for a salto (.39 s), opens into an
  aerial (.44 s), and rolls over a shoulder after a hard fall (.32 s). Her back, free hand and heels stay near
  the wall as she slides. The layers take their timing from the controller and strike clock. Press L in the game or use
  the checkbox on Puppetworks' Layers page to switch to the earlier animation (`BatterTuning::layered`).
  Rooms and tunnels under the ground without windows are lit as at night in the game (`prkos::daylightIn`);
  Foundry still shows them by day.
  A bar shows the stage, the share and the time left while a level loads.
  Levels can supply fog, wind and lamps through `atmosphereV1`. The renderer combines the game and
  ATLAS preview with one GPU lighting pass over terrain, buildings, posed actors and vegetation.
  Automatic selection uses local rays for compatible lights and R-HRC for more complex emission.
  Fog edges follow terrain and building contours at display scale. By default only boundary tiles
  store detailed coverage. ATLAS can compare the edge modes independently of the light grid.

- The [ATLAS console](atlas/README.md) in the optional `atlas` preset adds SOKRAT inspection,
  level loading, Aether fog, lights, shadow and quality controls, budget and capacity tracing,
  auto-scaling frame history, recording and simultaneous multi-effect stress tests.
  **Systems → RHIZOME** there is a prototype of a plant's tip ([prkos::rhizome](prkosEngine/rhizome/README.md)):
  one line that grows over walls, round corners, along and round the ribs of windows and through their joints,
  freely in five kinds or to a goal, and puts out side branches of up to four orders. It can prefer
  walls one sees and places it has not grown over yet. It has no leaves and no place
  in play yet.
  The [build monitor](tools/atlas/README.md) is read-only and local by default.

- The workspace builds as six products — Prkos Engine, Foundry, Seed & Sprocket, Puppetworks,
  MichelsonMorley, Nursery — on Linux and cross-compiles for Windows x64.
- `cmake --workflow --preset check` configures, builds and runs every test.
- Rock terrain comes from the generator in `prkosEngine/procgen/terrain`, painted by
  `prkosEngine/procgen/terrainPaint`. It began as a port of the `terrainGen` JavaScript prototype and
  is developed in C++ only; fixture tests pin its output bit for bit on every platform. The previous
  rock terrain is gone.
- Foundry edits that terrain the way the prototype does: draw a walkable line with Shift+drag, drag,
  add and delete its points, tune seed and shape in the Terrain tab, and give a single line its own
  arches, legs, coves, holes and benches, and a cave floor line its own passage, ceiling and back
  wall, without changing the other lines' rock, and make its gallery a closed cave: dark rock behind
  the back wall and only the light its mouths and shafts let in. Walls higher than 12.5 m are staircases of cliffs
  with walkable benches; two of them facing each other make a canyon. A drop between two cave floors
  under one level opens a shaft between them. Edits show a preview at once and are generated in the
  background; each is one undo step. The Rock look section switches a terrain between its Legacy look and
  OchreV1, tunes OchreV1's parameters, palette and colours (what only paints the rock generates nothing)
  and shows its masks on the canvas. OchreV1 gives the rock openings by its compactness, worn edges and
  places where its outer layer has broken away. The terrain has no authored size: it reaches around its lines
  and under the rest of the level (`prkos::terrainExtent`), and a line may rise up to 120 m above the
  ground line. The rock is generated in pieces, one per group of lines whose rock touches, with
  plain ground between them: an edit regenerates only the pieces it changes, they build on several
  threads at once, and the rest of the level never changes a piece's rock (`prkos::TerrainPiece`).
- Foundry's camera works like the prototype's (wheel zoom around the pointer, drag empty space to
  pan, F to fit) and a minimap in the canvas corner shows the whole level.
- One perspective per level (`prkos::Perspective`, Foundry's Display tab): the view angle and the
  sun of the rock and the buildings alike. Characters walk as deep behind the front of a floor as behind
  the front of the rock: buildings are drawn a third of a metre below their gameplay outline, as the
  rock's walkable plates are.
- Lamps light buildings and the rock and cast their shadows as the sun does (up to four a frame); a
  light strip shines, and casts its shadows, from all along it, and a cone lights what it is turned to.
  A level's lamps hang at any depth in a room (`prkos/runtime/levelLamps.hpp`). One lamp follows the pointer in Foundry
  (Display tab, K), to see their relief, normal maps and gloss answer to light. One light, the level's
  sun and ambient light, lights it all, each surface answering by its material, and the sun's shadows
  are cast on the GPU and kept while nothing changes: the rock and the buildings set into it shadow each
  other, each at its real depth, and the rock a building takes casts none.
  Characters in a dark cave take the cave's light (`prkos/geometry/daylight.hpp`). The game passes this
  light to the renderer as Foundry does.
- One level of detail for the rock's tiles and the shadows (`prkos/render/detail.hpp`, Foundry's
  Display tab, the game's `--detail`): Full (the default), Half or Quarter of the screen's
  resolution.
- Buildings are the only structures (`prkosEngine/procgen/buildings`); the generators before them are gone.
  The designer draws plain rectangles with Foundry's Building tool, snapped to the grid, to the rooms
  around them and to floors nearby, and moves and resizes them. Rooms that share part of an edge are
  cast as one building, like cells of a honeycomb: one smooth outer contour whose every stretch is
  shaped by the room behind it (small rooms almost capsules, halls with calm roofs, tall rooms with
  bulging walls and domed tops, waists where rooms meet), every room hollowed out with coved floors,
  the structure thickening round corners and where rooms join, one partition between neighbours and
  one deck between storeys, rooms drawn over each other one open space; gaps between rooms stay open.
  Openings are proposed by themselves: passages through partitions, entrances where ground outside
  lies within half a metre of a floor, on any walkable surface of the terrain or a roof (or
  further below, so every group of joined rooms near ground gets one) and, on request, hatches through
  decks. The designer moves, resizes, closes and adds them in Foundry; the level keeps only those
  decisions. Buildings are drawn in the level's view: the
  front cross-section, every room's rear wall with its windows, the tops of roofs and floors, and the
  front's edges rounded back into the depth (profile E: by the local thickness, with coves at the rear
  wall and jambs in side openings; or flat with a bevel). What is drawn is what characters
  meet (`prkos/level/builtGround.hpp`): they run down a rounded roof, stop in the cove at a wall and bump
  their heads on a vault. A level that holds objects of the earlier generators keeps them in its file:
  Foundry names them when it opens and neither it nor the game shows them.
- All buildings of a level are cast from one ceramic with patches of four colours in its mass
  (`prkos/procgen/buildings/material.hpp`): a pattern in space that runs on over coves, rounded edges, tunnels,
  platforms and supports, in five palettes, with a fine relief, light wear and the minerals the rock leaves on
  it. Its skin has large shallow cells, cracked along their borders and finely crackled in places, as relief
  the light sees (kept on the GPU as the view moves). The designer sets the palette, the seed, the patch size,
  the cells, the crackle and the strengths in Foundry's Buildings tab.
- Lamps are cast into rooms with the buildings (`prkosEngine/procgen/lightFixtures`): blown glass, one to ten
  balloons, held by metal branches that grow out of one to four mounts on the walls, the ceiling and the floor.
  The designer hangs, drags and tunes them in Foundry's Building tool, mode Lamp; the level keeps the recipe
  (`lightFixturesV1`). They hang behind the characters, change nothing characters meet, and light the room by
  their own colour and power. What cannot be built is refused with its reason. There is one kind of lamp; its
  supply inside the wall and the places for sparks are only data (`sockets.hpp`): no cables, no states.
- Rear walls of rooms and tunnels have windows (`prkos/procgen/buildings/windows.hpp`): the designer draws a
  rectangle in Opening mode and picks a kind (a mosaic of openings that fit together, three panoramas
  with ribs, a clerestory, vents), and the openings, clean ceramic frames and ribs are cast from it by
  seed. They follow the finished building: floors, decks, supports and rock keep their place, whichever was
  drawn first, and only the windows a change reaches are worked out again. A platform can ask for columns
  inside a room. Windows in walls are open, without glass. The same windows can lie in the roof of a
  room, with glass, where nothing lies on it: they reach over its front and its back edge, sun and
  the night sky shine in, their frames and ribs cast shadows into the room, and the roof stays solid to walk
  on.
- Buildings also have tunnels: the designer clicks their points in the Building tool's Tunnel mode,
  with snapping (tunnel ends, openings, tunnel lines, room floors, the grid), 15 degree steps and a
  live cast. One tunnel is a corridor, a slope and a shaft in turn; its line is its floor (exactly
  where characters walk) or its centre, a shaft's always its axis. Tunnels are cast in one piece with
  the rooms they reach: rounded bends, junctions without inner walls where tunnels cross (unless the
  designer keeps them apart), entrances through walls, roofs and floor slabs where they enter a room,
  open mouths where they reach ground. Their points, segments and widths are edited on the canvas,
  their settings in the inspector; a tunnel in the rock cuts it unless asked not to.
- Buildings also have platforms: the designer clicks the points of a slab's top in the Platform mode
  (snapping to platform ends, tunnel floors, platform tops, room floors, the ground, the grid; never
  steeper than 70 degrees). A slab is cast in one piece with the rooms, tunnels and platforms it
  reaches or lies on, blending into them below and above (a wall rises from its top in a cove, two
  crossing tops blend lightly), its top on tunnel floors with no threshold. Supports are
  placed by themselves where a slab hangs free: a bridge between two bearings, a cantilever from one
  (anchored in the exposed rock or a wall), a branching column from what lies below, all one rounded
  piece in depth: on the ground the column's foot spreads in ribs the rock buries, on another slab, a
  deck or a roof its trunk widens into that top and stops short of a free end. A slab nothing can
  carry is marked. They are shown in outline while the designer
  drags and in depth after, and are for the eye only.
- Buildings are set into the terrain they stand in, worked out again from the terrain and the
  buildings as they are, so the order they were drawn in does not matter and moving or deleting one
  gives the rock back, caves included (`Building::cut`, `prkos/procgen/buildings/terrainCut.hpp`,
  `prkos/level/builtGround.hpp`). Rooms and tunnels take the rock their envelope covers, with the free
  space of their openings; a platform takes what its slab covers, supports none. Foundry's lit view
  draws them against the rock's real depth, the rock closing over the edge of the mass in a thin
  contact seam where it lies against it, never entering a free space; the walkable lines are the rock's less what buildings
  take, plus their floors. Supports stand only on rock that is left; an entrance
  into solid rock is marked and not dug; a tunnel end in a cave or the open air opens, one in solid
  rock stays closed. A room or platform can keep the rock whole (Terrain masking off).
- Where buildings meet the rock it keeps traces of it (`prkosEngine/procgen/terrainContact`): rock
  broken to pieces up to 1.5 m from portals, sides and roofs, with stretches left whole between, sediment
  against the rock and in the corners over roofs, stones, erosion, and minerals on rock and shell. All of
  it is derived, for the eye only and made in the background, block by block:
  nothing that is walked on or carries anything changes, and `--contacts off` gives the picture without
  it. Walkable plates, platforms and anchors only take the colours. Not done: roughness (the rock's
  shader has none to change).
- Interface tests (label `gui`) drive the real editor window with synthetic input: the Terrain tool,
  the Rock look section, the Building tool and its Tunnel and Platform modes, the rulers and the grid, and the
  Generate Playground dialog.
- What the batter can do is measured by running her real controller (`seedAndSprocket/puppetMaster`, the
  Movement Analysis of Puppetworks' Course page): heights, distances and times of her run and jumps and how
  far a running jump reaches at every height, saved as a movement profile (`prkosEngine/motion/profile`).
  Foundry's rulers, grid and snapping count in metres, centimetres or those lengths, each axis on its own, from
  the world's origin or a vertex. Its Tools, Generate Playground lays out a new level to such a profile
  (`prkosEngine/procgen/playground`): gaps, steps, slopes, caves, tunnels, buildings, bridges and platforms in
  shares of her measures, one zone or several; the level is an ordinary one and needs no profile. A test has
  the batter play all of it.
- Characters move and are animated by the engine's motion modules, ported from the `playerMagic`
  JavaScript prototype and checked against recordings of it (most values to 1e-9): body physics from
  editable speed, jump and climb curves (`motion/platformer`); a biped's generators — idle, gait,
  flight, landing, wall slide, slide, roll, aerial, climbing, the bat swing, look and style — joined
  by `motion/animator`; the four-legged Crawler and its running jump (`motion/crawler`); thrown things
  (`motion/ballistics`). It parts from the prototype where the prototype is wrong for a level's rock: slopes are
  sprinted up, not climbed at 2 m/s; ground steeper than 70 degrees is a wall she slides down, never ground to stand
  on or run up; a double jump does
  not throw the pelvis back; and a pose that leaves the body, or jumps against it, is brought back to it.
- Characters are 3D models that follow the rig. A skin is a folder
  (`assets/characters/<character>/skins/<skin>`) that holds a GLB or names a generator; the batter has
  four. The game and Puppetworks start with `model-d`. Its 25 measurements in Puppetworks adjust
  the clothing and body around the same rig. Press Ctrl to switch to `design-b` and back. The other
  skins are `protagonistica-b` and `prototype`. The Crawler defaults to `crawler-j`,
  whose weathered enamel and brass share three embedded material maps. Its eyes glance around, tap
  together and follow the predicted path. Springs and sliding pistons build on the GLB's keyed turn. The generated Crawler remains
  available with `--crawler-skin prototype`. The bat and seed come from `procgen/figures`.
  Models are drawn in the level's light and cast and
  take the sun's and the lamps' shadows.
- The rules of play are a headless library (`seedAndSprocket/play`): any number of batters and
  Crawlers, each driven by a control source through input actions (keyboard, gamepad); seed kinds as
  data; anything can be made strikeable by the bat; the batting help; exact replay.
- The game plays in Foundry levels: a batter and a Crawler start on the level's first walkable line
  (`--spawn x y` overrides, a click moves the start), the camera follows, seeds are thrown and batted. They meet a plainer rock than
  the one drawn: floors within 4 cm of it, walls and ceilings without chips to catch on. Buildings are part of
  the level: characters walk on their floors, through their openings and tunnels and over their platforms
  (supports let them pass), and they look as in Foundry, set into the rock with their material and the traces
  where they meet it (`prkos/runtime/buildingScene.hpp`), in the day's light and the lamps'. Play starts in fixed
  moonlight from behind the rooms. The rear window and skylight ribs cast shadows on the floor.
  Behind every level stand a sky and four ranges of mountains in parallax, with stars, a nebula,
  a galaxy and a full moon at night (`assets/backdrops/default.json`). The sun and moon follow the
  same path half a day apart when `--day S` supplies a positive period. Lanterns hang
  along the ground and the batter's eyes light the way as her head turns.
- Puppetworks, the character workbench, with one playback speed for all its pages at the window's foot: a Course page (the course edited with the mouse while
  playing, players and who drives what, panels of every tuning, the reaction test), a Layers page (the layered
  animation: its layers and what each takes, every number, the bat's arcs, strips of twelve pictures), a Rig page (poses,
  gaits, style, joint editor, self tests) and a Curves page (speed, jump and climb graphs with live
  markers, the physics sliders).
- SOKRAT decides what of a level is prepared when and what stands in while it is late
  (`prkosEngine/sokrat`, record and measurements in [docs/SOKRAT_STATUS.md](docs/SOKRAT_STATUS.md)). The game shows coarse rock where detail is late, never a hole; rock is painted by when the
  view will need it; the shadows of a passing day keep their depth and move in steps of a pixel; the rock's
  textures have a hard limit, under which it is shown coarser, and are all made while the level loads; the rock
  around the other characters is painted before the view goes there; a change of character takes the camera there
  in one movement, and the character takes commands when it can be seen well; only the triangles of buildings near
  the view are drawn; play is the same however it is drawn; the shadows, and the rock if the player allows it, get
  coarser when frames are late. Not tried: a weaker GPU than the Radeon 780M, and any of it on Windows.
- Aether, the engine's particles, fog and light transfer (`prkosEngine/aether`): effects as JSON
  (`assets/effects`), a fixed-step simulation of particles and a shared medium, R-HRC light transfer
  through the plane with obstacle masks, a CPU reference renderer and the same passes on the GPU
  (`prkos::render::AetherGpu`, under 0.4 % from the reference). MichelsonMorley, the effect workbench,
  writes, previews (on the CPU reference or the GPU), lights, compares and measures effects in preview
  scenes of its own; `michelson-morley --gpu-report <folder>` writes a performance page of both renderers.
  Its acceptance scenarios run head-less on its own scenes (`michelsonMorley/tests/acceptanceTests.cpp`).

- [Meadow Lab](seedAndSprocket/README.md#nursery--meadow-lab) combines seeded flower groups,
  low cover and grass across a 30 m walk. Foundry and the game share the baked placement.
- [Grass Patch](nursery/README.md#grass-patch) profiles and painted surface masks work in Nursery,
  Foundry and the [Grass Lab](seedAndSprocket/README.md#nursery--grass-lab) development levels.
  Staggered crowns fill the planted area and overlap the character's legs in the foreground.
- [Nursery 0.4](nursery/README.md) adds an assembly editor with shared 3D organ surfaces,
  a hierarchy of attachments and saved per-part overrides. Editable poppy and iris examples
  demonstrate lobed and sword-shaped foliage, pinnate and parallel veins, stamens and pistils.
  Assembly and Library share layered materials, adaptive cached maps and thin-surface lighting.
  Nursery edits flowers in four habitats and exports a shared vegetation
  library. Field previews three depth planes with instanced flowers, grass and surface moss.
  The Library edits reusable 3D constructions and compares them to side projections. The camera
  zooms around the cursor. A 3 km field tests aggregate bloom coverage with 300,000 grass sources.
  Foundry previews plants on walkable rock with **Vegetation** or **P**, off at startup. Saved
  planting settings and clearings reach Seed & Sprocket when **Show in game** is enabled.
  Both load saved Nursery assemblies and [mixed gardens](assets/vegetation/nursery.garden.json).
  The [Nursery level](assets/levels/examples/nursery.json) shows five species. Close roots reuse
  the workbench's 3D surfaces, wind response and material cache. Distant roots use the field pass.

## Missing

- Vegetation is decorative. Crawler activation and persistent plant interactions are still missing.

- Foundry has no inspector for atmosphere records yet. Game fog uses a projected play plane.
  Four light sources get detailed surface shadows. All other lamps in range use tiled lighting.
  MichelsonMorley owns full HDR display and bloom.
  GPU particles, per-pass GPU attribution and physical residency counters remain unavailable.
- Gameplay beyond batting: no enemies, pickups, progression, sound or scores. Levels have no spawn
  points yet.
- Of what Puppetworks tunes, the seed kinds and the Crawler's sizes are not saved: those edits live until it closes.
- Not compared with the prototype, which has one batter: a Crawler steered by a player, hits in the
  air, two batters at once. The game's play smoke tests need a GPU.
- Skins: `protagonistica-b` has about 120 000 triangles and one flat hair colour (the renderer has no
  vertex colours). A model casts no shadow on itself; on others it casts that of a few capsules along
  its joints.
- Later: a refactor of the ported motion code's content, not its shape — the three long functions
  (`gait.cpp`, `slopeFeet.cpp`, `slopeArms.cpp`), one shared layer for foot placement, bat handling
  and transitions, one callable-reference type instead of three, the bat grip for any held item,
  smaller motion fixtures (21 MB).
- Buildings have no stairs, equipment, foundations or lighting of their own yet (they take the level's
  shadows and lamps, so the inside of an unlit room is dark) and have no navigation.
  Without a GPU, Foundry draws them over the rock with no cut; a buried room's rear windows show the
  backdrop, since the rock is known only to its front surface. Supports: slabs and buildings hold
  each other up (a row of columns under each free run, as many as its height asks for, placed from the
  highest slab down so that loads run straight down; a building in the air stands on columns of its
  own), but two supports are never joined into one trunk, the rib between a bridge's two sides runs
  straight under a curved slab, and a support's surface is made on the editing thread
  (reused while its outline stays). Jambs are drawn only in side openings, not where a tunnel runs
  in.
- The target hardware is not chosen yet. On a GeForce GT 710 the game's demo takes about 9 ms a frame
  with the level's own sun, 30 ms with four lamps, 46 ms with the day passing and 66 ms with both
  (`docs/PERFORMANCE.md`, which proposes what to do about it).
- The rock's tiles bake the shadow of their own detail (shingles, tunnel walls) for the level's sun, and
  keep it as the day's sun moves; a lamp casts none at that scale. The daylight in caves lets the
  day's sun in where it let the level's. Without a GPU, Foundry shows rock and buildings as flat silhouettes.
- The terrain painter has visible artefacts: thin olive lines on some plate joints and a bright
  sliver on the rim of a hole. There is no pixel-exact reference for the painter yet, only
  structural checks, so these are not caught by a test.
- The Windows build is compiled but has not been run on Windows.
