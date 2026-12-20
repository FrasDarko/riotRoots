# playground

Lays out test levels to a movement profile (`prkos/motion/profile`): gaps, slopes, steps, shafts and tunnels in
shares of what a character was measured to do. It returns what a designer would have drawn — ground lines,
rooms, tunnels, platforms, openings — and `prkos::playgroundLevel` (level/) makes an ordinary level of it.

| File | Holds |
| --- | --- |
| `include/.../playground.hpp` | zones, options, the tests with their edges, `generate` |
| `src/course.*` | the walkway a zone is laid along: slabs, pits, the rock under both; the dice of a zone |
| `src/openZones.cpp` | Terrain, Canyons, Caves, Bridges, Platforms |
| `src/builtZones.cpp` | Tunnels, Single Building, Two Buildings |
| `src/playground.cpp` | the table of zones, the options' rules, how many platforms fit, zones one after another |

## Rules

- **Edges are built, not rock.** The rock's surface strays from its drawn line by up to 0.7 m, so every edge a
  test is measured from is the end of a slab, the face of a room or the floor of a tunnel. The rock lies a bed's
  depth under the slabs, and its faces start behind their ends. What is cast is what she meets, so faces do
  not swell (`Style::swell` 0) and a roof in a test carries a slab from face to face: without one its corners
  are round. Only the end of the Terrain zone and the floor
  of a cave are walked on as rock.
- **A gap is the measure's share**, `ratio * JD`, or `ratio * reach(dy)` where the edges differ in height. It is
  never stretched to fill a length: what is left of one goes to the ends (`fit`).
- **Nothing hangs.** A slab the buildings' generator finds no room for a column under, narrow or low, lies on a
  pillar (`Course::stand`).
- **A miss costs a climb.** Under a gap lies a floor she gets out of with a quarter of her best jump to spare,
  on both sides, so the widest samples cut nothing off.
- **Nothing is made up.** A test whose measure the profile lacks is left out and named in `notes`.
- **A zone does not know its neighbours.** Each has dice of its own (seed and zone), so it has the same measures
  alone and after others. They are thrown for visuals also where none are wanted: what is solid never depends
  on them.
- **No snapping.** Distances are written as they come out of the profile.

## Limits

- A level's rock is at most 600 m wide (`terrainMaximumWidthM`). All eight zones take 555 m for the game's
  batter; `playgroundLevel` refuses more.
- A cave's ceiling follows its floor at one height, at most 9.1 m: the rock has no ceiling line of its own.
- Platform ends inside a room are cast 0.2 m longer than drawn; `indoorEndM` takes that off.
- A level keeps no start: the game puts her on its first walkable line, which over a cave is the cave's roof.
  `--spawn 1 -1` starts at the first zone.

## Tests

`engine.playground.*` measures the collision of every zone, alone and together, for two profiles.
`game.playground.*` has the real batter, by the profile Puppetworks exports of her, jump the gaps, climb out of
the pits and go through every zone both ways.
