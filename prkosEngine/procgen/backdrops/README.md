# backdrops

The pictures far behind a level, painted from a recipe: `stars`, `nebula`, `galaxy`, `star` (one bright star),
`clouds` and `mountains`. Pure and deterministic; no clock, no SDL.

| Header | Gives you |
| --- | --- |
| `prkos/procgen/backdrops/backdrops.hpp` | `Recipe`, `paint`, `problem`, and `kinds`: every kind with its numbers, their usual values and limits |

Depends on: nothing. Target: `prkos::backdrops`.

```cpp
prkos::backdrops::Recipe recipe{.kind = "mountains", .seed = 7, .width = 2048, .height = 512};
recipe.numbers["snow"] = 1;                                  // none
prkos::backdrops::Picture range = prkos::backdrops::paint(recipe);
```

A picture holds no hour of the day. The first four kinds are light on black, to be added to the sky. Clouds and
mountains hold the light that reaches them from the left (red) and from the right (green), their snow (blue) and
their coverage (alpha), so one picture serves dawn, day and night. Everything but the galaxy and the bright star
joins at its left and right edges; stars join at the top and bottom as well.

Which pictures stand behind a level, where, how fast they pass and in what colours: Aether's backdrop
(`prkos/aether/backdrop.hpp`, [BACKDROPS.md](../../aether/BACKDROPS.md)).

To add a kind: its numbers and its name in `src/backdrops.cpp`, its painter in `src/`.
