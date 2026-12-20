# Status

One page: what works, what is in progress, what is missing. Update it when that changes.

## Works

- The workspace builds as four products — Prkos Engine, Foundry, Seed & Sprocket, Puppetworks — on
  Linux and cross-compiles for Windows x64.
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
- Structures meet the rock without help: deck columns find the first rock below them, and a room
  drawn into the rock is dug into it (`prkos/level/excavation.hpp`), and a room standing on the ground
  is set into it on a floor of its own. Every room gets a way in:
  open doorways where ground meets its sides, and tunnels between rooms in the rock and out to the
  air. Thresholds, tunnel mouths and ramps are walked without a gap or a step: doorways to the
  outside have sloping landings, tunnel floors are rounded and land on the ground at their mouths.
  The terrain is painted as generated and rooms and tunnels are drawn over the cut; then rock is
  laid over them where they meet it (`prkos/level/earthworks.hpp`): broken lips over the outer edge
  of walls, roofs, floor slabs and props in rock, and earth heaped with stones where a wall or a
  prop trunk comes out of the ground.
- Rooms are drawn in depth like the terrain: each reaches back by a depth from its purpose and
  width, floors and roofs show their upper faces, the rear wall stands at the room's depth and an
  open doorway shows its floor and the wall behind it. Roofs under rock show no face.
- One perspective per level (`prkos::Perspective`, Foundry's Display tab): the view angle and the
  sun of the rock and the rooms alike. Characters walk as deep behind the front of a floor as behind
  the front of the rock: rooms are drawn a third of a metre below their gameplay outline, as the
  rock's walkable plates are.
- Lamps light rooms, castings, buildings and the rock and cast their shadows as the sun does (up to four a
  frame); one follows the pointer in Foundry (Display tab, K), to see their relief, normal maps and gloss answer
  to light. The rock and the rooms are drawn in one GPU pass;
  the rock is lit there from its painted surface with the painter's own shading. One light, the level's
  sun and ambient light, lights it all, each surface answering by its material, and the sun's shadows
  are cast on the GPU and kept while nothing changes: rock, rooms, castings and the buildings set into the
  rock shadow each other, each at its real depth (every room is 3.8 m deep, as deep as the rock's walkable plates); the
  rock dug out of a room casts none. Painted rooms keep their colour in shadow and are not burnt white by
  the sun. Inside a room only the light its openings let in reaches it (`prkos/geometry/daylight.hpp`): a
  room whose rear windows see the sky is lit as in the open, a room without windows gets light by its
  doorways and tunnels and is dark further in, lit by its lamps; rooms and castings in a dark cave take
  the cave's light. The game passes this light to the renderer as Foundry does.
- One level of detail for the rock's tiles and the rooms' surfaces (`prkos/render/detail.hpp`, Foundry's
  Display tab, the game's `--detail`): Full (the default), Half or Quarter of the screen's
  resolution.
- A room's drawn rectangle is its functional space and its shell stands around it: one parametric
  shape generator (`prkos/procgen/architecture/roomShape.hpp`) with presets — rectangular,
  trapezoid, asymmetric, vaulted, leaning, irregular, composite — chosen by purpose and seed unless
  the designer picks one. Neighbours, decks and the rock over a dug room limit how far it reaches.
- Tunnels have their own geometry (`tunnelShape.hpp`): an eased floor, a ceiling by its own profile
  (follow, level, arched, segmented) over a kept clearance, and flared mouths. Rooms and tunnels
  stand a structural frame of seeded, organically flaring ribs behind the gameplay plane (posts,
  arches or braces, a portal where a tunnel meets a room), and their rear wall infill sets panel
  pitch, window density and spread, and recessed bays. None of it touches collision.
- Touching rooms grow together: a neighbour keeps only the shared part of a wall plain, a room keeps
  its roof beside a taller one, and coves and brackets round the corners between them. A room that
  cannot be built changes nothing around it; a room drawn over part of another is fitted beside it,
  and a framed region no longer takes a room's space. A raised room props itself on the roof of a
  room under it, or rests on the wall of a room beside it, so a bridge between two towers stands.
  Props stand in depth: the roof under them stays whole behind them, and under a deep room a
  darker second row stands at the back.
- Rooms are cast organically by default: walls spring into their roofs and flare at their feet,
  free eaves and slab ends are rounded, and free outer faces swell irregularly (bowed walls, crowned
  roofs, bellied floors) while the interior stays as drawn. A room raised over the ground stands on props whose
  trunks fork into limbs like trees, or on a pedestal where the ground is close; the ground under a raised
  floor never cuts it open.
- Rooms can be finished in five painted palettes (skins `seed-and-sprocket-a` to `seed-and-sprocket-e`)
  from the layered material pack in `assets/materials/seed-and-sprocket-v3`: clean bases (welded, riveted
  and corrugated sheet, cast panels, boards, tiles, plaster, floors, glass, strips and profiles) painted
  in the palette's colours with visible brush strokes over older coats of other colours that show where
  the paint has flaked off, then stained, damaged through to primer, cement, brick, wood or bare steel,
  and rusted, each by an amount the skin gives. A skin's maps keep the size they were painted at and load
  in the background when a room first shows them. The rear wall has a wainscot below its sill, of a
  height each room picks. Each palette has four colour schemes; every room keeps one, so the rooms of a
  building differ. Slab fronts are layered (deck plate or thin roof cladding over a beam), joints carry
  bolted plates (long ones on wide walls, tall ones on slender ribs) and frame ribs stand in shoes.
- A new building module replaces the rooms above (`prkosEngine/procgen/buildings`, in progress). The
  designer draws plain rectangles with Foundry's Building tool, snapped to the grid, to the rooms
  around them and to floors nearby, and moves and resizes them. Rooms that share part of an edge are
  cast as one building, like cells of a honeycomb: one smooth outer contour whose every stretch is
  shaped by the room behind it (small rooms almost capsules, halls with calm roofs, tall rooms with
  bulging walls and domed tops, waists where rooms meet), every room hollowed out with coved floors,
  the structure thickening round corners and where rooms join, one partition between neighbours and
  one deck between storeys, rooms drawn over each other one open space; gaps between rooms stay open.
  Openings are proposed by themselves: passages through partitions, entrances where ground outside
  lies within half a metre of a floor, on any walkable surface of the terrain, a path or a roof (or
  further below, so every group of joined rooms near ground gets one) and, on request, hatches through
  decks. The designer moves, resizes, closes and adds them in Foundry; the level keeps only those
  decisions. Buildings are drawn in the level's view: the
  front cross-section, every room's rear wall with its windows, the tops of roofs and floors, and the
  front's edges rounded back into the depth (profile E: by the local thickness, with coves at the rear
  wall and jambs in side openings; or flat with a bevel). The cast outline never changes the rooms'
  floors or their solid. Foundry no longer generates, shows or edits the earlier rooms: a level that holds them
  keeps them in its file, the game still shows them, and Foundry's code for editing them is still to be
  removed.
- All buildings of a level are cast from one ceramic with patches of four colours in its mass
  (`prkos/procgen/buildings/material.hpp`): a pattern in space that runs on over coves, rounded edges, tunnels,
  platforms and supports, in five palettes, with a fine relief, light wear and the minerals the rock leaves on
  it. Its skin has large shallow cells, cracked along their borders and finely crackled in places, as relief
  the light sees (kept on the GPU as the view moves). The designer sets the palette, the seed, the patch size,
  the cells, the crackle and the strengths in Foundry's Buildings tab.
- Rear walls of rooms and tunnels have windows (`prkos/procgen/buildings/windows.hpp`): the designer draws a
  rectangle in Opening mode and picks a kind (a mosaic of openings that fit together, three panoramas
  with ribs, a clerestory, vents), and the openings, clean ceramic frames and ribs are cast from it by
  seed. They follow the finished building: floors, decks, supports and rock keep their place, whichever was
  drawn first, and only the windows a change reaches are worked out again. A platform can ask for columns
  inside a room. Windows are open; there is no glass, and no light of its own comes in through them.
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
  take, plus their floors and the drawn paths. Supports stand only on rock that is left; an entrance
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
  the Rock look section, the Building tool and its Tunnel and Platform modes, and a level with
  rooms of the earlier generator.

- Characters move and are animated by the engine's motion modules, ported from the `playerMagic`
  JavaScript prototype and checked against recordings of it (most values to 1e-9): body physics from
  editable speed, jump and climb curves (`motion/platformer`); a biped's generators — idle, gait,
  flight, landing, wall slide, slide, roll, aerial, climbing, the bat swing, look and style — joined
  by `motion/animator`; the four-legged Crawler (`motion/crawler`); thrown things
  (`motion/ballistics`). It parts from the prototype where the prototype is wrong for a level's rock: ground
  steeper than 70 degrees is a wall she slides down, never ground to stand on or run up; a double jump does
  not throw the pelvis back; and a pose that leaves the body, or jumps against it, is brought back to it.
- Characters are 3D models that follow the rig. A skin is a folder
  (`assets/characters/<character>/skins/<skin>`) that holds a GLB or names a generator; the batter has
  three (`design-b`, `protagonistica-b`, the generated `prototype`), and the Crawler, the bat and
  the seed are generated (`procgen/figures`). Models are drawn in the level's light and cast and
  take the sun's and the lamps' shadows.
- The rules of play are a headless library (`seedAndSprocket/play`): any number of batters and
  Crawlers, each driven by a control source through input actions (keyboard, gamepad); seed kinds as
  data; anything can be made strikeable by the bat; the batting help; exact replay.
- The game plays in Foundry levels: a batter and a Crawler start on the level's first walkable line
  (`--spawn x y` overrides, a click moves the start), the camera follows, seeds are thrown and batted. They meet a plainer rock than
  the one drawn: floors within 4 cm of it, walls and ceilings without chips to catch on. Buildings are part of
  the level: characters walk on their floors, through their openings and tunnels and over their platforms
  (supports let them pass), and they look as in Foundry, set into the rock with their material and the traces
  where they meet it (`prkos/runtime/buildingScene.hpp`), in the day's light and the lamps'. A day and a night pass
  every minute (the sun and the moon go round and light the level, `prkos::paint::SkyLight`), lanterns
  hang along the ground and the batter carries one.
- Puppetworks, the character workbench: a Course page (the course edited with the mouse while
  playing, players and who drives what, panels of every tuning, the reaction test), a Rig page (poses,
  gaits, style, joint editor, self tests) and a Curves page (speed, jump and climb graphs with live
  markers, the physics sliders).

## Missing

- Gameplay beyond batting: no enemies, pickups, progression, sound or scores. Levels have no spawn
  points yet.
- Puppetworks does not save tunings (edits live until it closes) and the game reads no tuning file.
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
  keep it as the day's sun moves; a lamp casts none at that scale. The daylight inside rooms lets the
  day's sun in where it let the level's. Without a GPU, Foundry shows rock and rooms as flat silhouettes.
- The terrain painter has visible artefacts: thin olive lines on some plate joints and a bright
  sliver on the rim of a hole. There is no pixel-exact reference for the painter yet, only
  structural checks, so these are not caught by a test.
- The Windows build is compiled but has not been run on Windows.
