# Status

One page: what works, what is in progress, what is missing. Update it when that changes.

## Works

- The workspace builds as three products — Prkos Engine, Foundry, Seed & Sprocket — on Linux and
  cross-compiles for Windows x64.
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
  background; each is one undo step. The terrain has no authored size: it reaches around its lines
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
- Lamps light rooms, castings and the rock and cast their shadows as the sun does (up to four a frame);
  one follows the pointer in Foundry (Display tab, K), to see their relief, normal maps and gloss answer
  to light. The rock and the rooms are drawn in one GPU pass;
  the rock is lit there from its painted surface with the painter's own shading. One light, the level's
  sun and ambient light, lights it all, each surface answering by its material, and the sun's shadows
  are cast on the GPU every frame: rock, rooms and castings shadow each other, each at its real depth
  (every room is 3.8 m deep, as deep as the rock's walkable plates); the rock dug out of a room casts
  none. Painted rooms keep their colour in shadow and are not burnt white by the sun. Inside a room only
  the light its openings let in reaches it (`prkos/geometry/daylight.hpp`): a room whose rear windows see
  the sky is lit as in the open, a room without windows gets light by its doorways and tunnels and is
  dark further in, lit by its lamps; rooms and castings in a dark cave take the cave's light. The
  game does not pass this light to the renderer yet.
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
  pitch, window density and spread, and recessed bays. None of it touches collision. In Foundry a
  tunnel is selected by clicking inside it; its geometry, frame and infill, and a room's, are set by
  sliders that change the level while they move, one undo step per drag.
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
- Rooms can be finished in five painted palettes (skins `seed-and-sprocket-a` to `seed-and-sprocket-e`, Foundry's
  Skins tab) from the layered material pack in `assets/materials/seed-and-sprocket-v3`: clean bases (welded,
  riveted and corrugated sheet, cast panels, boards, tiles, plaster, floors, glass, strips and
  profiles) painted in the palette's colours with visible brush strokes over older coats of other
  colours that show where the paint has flaked off, then stained, damaged through to primer, cement,
  brick, wood or bare steel, and rusted, each by an amount the skin gives and Foundry's Display tab
  scales (Weathering). A skin's maps keep the size they were painted at and load in the background when a
  room first shows them. The rear wall has a wainscot below its sill, of a height each room picks. Each
  palette has four colour schemes; every room keeps one, so the rooms of a building differ. Slab
  fronts are layered (deck plate or thin roof cladding over a beam), joints carry bolted plates (long
  ones on wide walls, tall ones on slender ribs) and frame ribs stand in shoes.
- A new building module replaces the rooms above (`prkosEngine/procgen/buildings`, in progress). The
  designer draws plain rectangles with Foundry's Building tool, snapped to the grid, to the rooms
  around them and to floors nearby, and moves and resizes them. Rooms that share part of an edge are
  cast as one building, like cells of a honeycomb: one smooth outer contour whose every stretch is
  shaped by the room behind it (small rooms almost capsules, halls with calm roofs, tall rooms with
  bulging walls and domed tops, waists where rooms meet), every room hollowed out with coved floors,
  the structure thickening round corners and where rooms join, one partition between neighbours and
  one deck between storeys, rooms drawn over each other one open space; gaps between rooms stay open.
  Openings are proposed by themselves: passages through partitions, entrances where ground outside
  meets a floor (or lies a step below, so every group of joined rooms near ground gets one) and, on
  request, hatches through decks. The designer moves, resizes, closes and adds them in Foundry; the
  level keeps only those decisions. Buildings are drawn in the level's view: the
  front cross-section, every room's rear wall, the tops of roofs and floors, a bevel along the front,
  in a neutral material. The cast outline never changes the rooms' floors or their solid. The earlier
  rooms are still drawn; their tools are hidden unless Foundry runs with `--legacy-rooms`.
- Buildings also have tunnels: the designer clicks their points in the Building tool's Tunnel mode,
  with snapping (tunnel ends, openings, tunnel lines, room floors, the grid), 15 degree steps and a
  live cast. One tunnel is a corridor, a slope and a shaft in turn; its line is its floor (exactly
  where characters walk) or its centre, a shaft's always its axis. Tunnels are cast in one piece with
  the rooms they reach: rounded bends, junctions without inner walls where tunnels cross (unless the
  designer keeps them apart), entrances through walls, roofs and floor slabs where they enter a room,
  open mouths where they reach ground. Their points, segments and widths are edited on the canvas,
  their settings in the inspector; a tunnel in the rock cuts it unless asked not to.
- Interface tests (label `gui`) drive the real editor window with synthetic input: the Terrain tool,
  the Building tool and its Tunnel mode, and an earlier room's shape and tunnel.

## Missing

- Gameplay: Seed & Sprocket opens a level and flies a camera through it; there is no player yet.
- Buildings have no stairs, supports, platforms, equipment, foundations, windows, textures or lighting
  of their own yet, are not drawn with the rock in the GPU pass (Foundry draws them over it, or behind
  it for tunnels that leave the rock whole), have no navigation and are not in the game.
- Nothing has been measured on the target hardware (`docs/PERFORMANCE.md`).
- The rock's tiles bake the shadow of their own detail (shingles, tunnel walls) for the level's sun; a lamp
  casts none at that scale. Without a GPU, Foundry shows rock and rooms as flat silhouettes.
- The terrain painter has visible artefacts: thin olive lines on some plate joints and a bright
  sliver on the rim of a hole. There is no pixel-exact reference for the painter yet, only
  structural checks, so these are not caught by a test.
- The Windows build is compiled but has not been run on Windows.
