# warren

Grows whole levels of buildings: a chain of houses over a canyon and a second chain buried under it, their rooms
grown one from another, for one character's measured jumps (`prkos/motion/profile`). It returns what a designer
would have drawn (the ground line, rooms with windows, openings, tunnels, platforms, lamps);
`prkos::warrenLevel` (level/) makes an ordinary level of it.

| File | Holds |
| --- | --- |
| `include/.../warren.hpp` | options, the parts of a warren, `generate`, and what it is made of, step by step |
| `src/growth.*` | the dice, the measures taken from the profile, a house growing room by room |
| `src/furnishing.cpp` | what stands in a room: platforms, windows, lamps |
| `src/warren.cpp` | the two chains, bridges and tunnels between them, the ground line, everything written out |

## Rules

- **The way of joining is chosen first**, then a room for it: a door, a hatch, a shared corner or a slanting ramp.
  A door fits nearly everywhere and would otherwise win every time.
- **Out of line on purpose.** Of forty places the one is taken that touches the most rooms and shares the fewest
  floor, ceiling and wall lines with them.
- **Walls are shared or far apart.** Two rooms touch along at least 1 m or lie 1.2 m apart; a side that ends within
  3 m of another room grows up to it.
- **No joint nobody could use.** After each joint both rooms are furnished on trial; without a way up to every
  opening the joint is taken back.
- **The way down comes before the rest of the house.** A house under half grown keeps a ramp through one of its
  floors free, and grows round it. A buried house is grown where that ramp ends, and preferably where a tunnel
  from the one before reaches it.
- **A jump needs its whole arc.** A platform is placed only where she can take off from a whole floor, where no
  slab and no ceiling lies in the arc, and where a wall or a column can carry it. The arc comes from the profile:
  the time a height takes at her run, less what a standing start costs.
- **Steep is a shaft.** Floors of ramps, bridges and tunnels stay under the 35 degrees at which she slides.
- **The rock follows the houses**: under their lowest floors, at least 2 m over what is buried, down under a
  bridge and up over a tunnel.

## Limits

- Not every seed gives a warren: `generate` throws when a house finds no place, and the next seed usually does.
  Neighbouring buried houses without a tunnel between them are named in `Warren::notes`; each is still reached
  from the house above it.
- A profile whose jump is no higher than the character needs to walk under a platform is refused.
- A level's rock is at most 600 m wide: eight houses of the default size do not fit.

`engine.warren.rules` checks the layout over several seeds; `game.lantern-hall` has the game's batter jump and
walk all of one. A new level: `warren_tests write <profile.json> <level.json> <seed>`.
