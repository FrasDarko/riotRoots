# Writing backdrops

What stands behind everything in a level: a sky and up to 12 layers, from the farthest to the nearest, that pass
more slowly the farther they are. One JSON file describes it, `assets/backdrops/default.json` unless the game is
given another with `--backdrop file.json`. The game reads the file again whenever it changes, so edit it beside
the running game: numbers and colours act at once, a changed picture is painted in about a second. A file with a
mistake is reported in the log and the earlier one stays.

```sh
build/release/bin/seed-and-sprocket --day-start .75 --day 60        # a day a minute, from midnight on
build/release/bin/aether-backdrop assets/backdrops/default.json night.ppm day 0 sun 0     # without the game
```

Lengths are **view heights**, colours `"#rrggbb"` as shown. Every colour and opacity is one value or
`{"day": ..., "twilight": ..., "night": ...}`. Unknown fields are errors.

## The backdrop

| Field | Meaning | Default |
| --- | --- | --- |
| `schema` | `"prkos.aether.backdrop/1"` | required |
| `speed` | multiplies the parallax of all layers: 0 holds them still | 1 |
| `viewHeight` | height of the view, metres, at which sizes and parallax hold | 10 |
| `horizon` | height of the horizon in the view, from its top | 0.62 |
| `verticalLimit` | the farthest a layer goes up or down | 0.1 |
| `sky` | colours: `zenith`, `middle`, `horizon`, `ground`, and `air`, what haze and mist turn colours into | black |
| `layers` | the layers, the farthest first | none |

## A layer

| Field | Meaning | Default |
| --- | --- | --- |
| `id` | a name no other layer has | required |
| `picture` | a recipe, see below, or `"sun"` for the sun by day and the moon at night | required |
| `parallax` | `[across, up]`: share of the camera's movement by which it passes; 0 is infinitely far | `[0, 0]` |
| `drift` | movement of its own, view heights a second to the right | 0 |
| `height` | height of the picture; for the sun or moon, its radius | 1 |
| `at` | the picture's middle: to the right of the view's middle, and below the horizon | `[0, 0]` |
| `opacity` | 0 leaves the layer out and costs nothing | 1 |
| `colour` | tint of what shines; the shaded side of clouds and mountains | white |
| `lit` | their side towards the light | white |
| `haze` | how far the air takes the colours, 0 to 1: the far ranges have the most | 0 |
| `mist` | the same towards the foot of the picture: parts one range from the next | 0 |
| `snow` | strength of the snow the picture has | 1 |
| `twinkle` | how much stars flicker | 0 |
| `glow` | strength of the halo around the sun, reduced for the moon | 0 |

A recipe is `{"kind": "mountains", "seed": 7, "size": [4096, 512], ...}` with the numbers of its kind:
`stars`, `nebula`, `galaxy`, `star`, `clouds`, `mountains`. The names, usual values and limits of the numbers are
in `../procgen/backdrops/src/backdrops.cpp`; a wrong one is answered with the list. `size` is in pixels. Take the
height a layer has on a large screen: `height` 0.3 on 1440 lines is 432, so 512.

## How many layers, and how fast

- **The land has four layers, at 0.03, 0.06, 0.12 and 0.24.** Each passes twice as fast as the one behind it: with
  less than about one and a half times, two ranges read as one; with much more, the depth falls apart into a
  picture and a foreground.
- **Not faster than about a quarter.** Nearer layers pull the eye off the character and look like ground she could
  stand on. **Not slower than 0.03 for land**: it would stand still while she crosses a room and count as sky.
- **The sky is nearly still**: stars 0.002, nebula, galaxy and star 0.004, clouds 0.012. A walk of 100 m moves
  the galaxy by 4 % of the view's height, so that it stays in the sky of a whole level.
- **The vertical share is half the horizontal one**, and `verticalLimit` keeps the horizon in view in deep and in
  high levels.
- **Land is cheap, light is not.** The pass goes from the nearest layer to the farthest and stops where nothing
  shows through, so two or six ranges cost the same; every layer that shines over the whole sky is read in every
  open pixel. Each picture also costs its size in GPU memory, 11 MiB for 4096 x 512; the default takes 76 MiB.
