# Writing Aether effects

An effect is one UTF-8 JSON file. The runtime reads it with `prkos::aether::EffectLibrary`; the same
loader is behind the `aether-validate` tool, so a file that passes the tool plays in the game. The shape
of the file is also given as a JSON Schema in [schema/effect.schema.json](schema/effect.schema.json); the
loader checks more than the schema can (fields that refer to each other, cycles of events, picture sizes).

## Conventions

- **Metres**, `x` to the right, **`y` downwards**. Gravity is `[0, 9.8]`; "up" is `-90` degrees.
- **Angles in degrees** in the file (`directionDeg`, `spreadDeg`, `rotationDeg`, `spinDeg`, `apertureDeg`).
- **Colours are linear light**, `[r, g, b]`; above 1 is HDR. Pictures are decoded once to linear,
  premultiplied colour (`colourSpace`, `alpha` say how they are stored).
- **Ids** are lower case: letters, digits, `-`, `_`, `.`, at most 64 characters.
- **Unknown fields are errors.** A misspelt key would otherwise be ignored and the effect would look
  wrong for no visible reason.
- **Numbers that vary per particle** are a *range*: `2`, `[1, 3]` (even between them), or bound to a
  parameter: `{"param": "power", "scale": 2, "offset": 0.5}`.
- **Curves over a particle's life** (t from 0 at birth to 1 at death): a constant, `[[0, 1], [1, 0]]`,
  or `{"keys": [[0, 1], [0.3, 2], [1, 0]], "interpolation": "smooth"}` (`step`, `linear`, `smooth`).

## The smallest valid effect

```json
{
  "schema": "prkos.aether.effect/1",
  "id": "puff",
  "emitters": [{"id": "dust", "rate": 20}]
}
```

Twenty white soft dots a second, 10 cm across, still, living one second, at the place the game puts the effect.
Larger examples are in [tests/fixtures/valid](tests/fixtures/valid): `sparks.json` (additive sparks that
light the fog), `explosion.json` (a flipbook, debris that bounce and leave embers, a flash, smoke and a
shock wave) and `lamp.json` (a light in a housing that shines through an opening).

## Fields

### The effect

| Field | Meaning | Default |
| --- | --- | --- |
| `schema` | Always `"prkos.aether.effect/1"`. Another version is refused. | required |
| `id` | Stable id the game creates the effect by. | required |
| `name`, `origin` | For people: what it is, who or what made it. | |
| `obstacleRadius` | Radius in metres for checking obstacles around a burst (0 to 64). | 0, disabled |
| `parameters` | Values the game or a tool may change while it plays. | none |
| `textures` | Pictures and flipbook atlases its emitters draw. | none |
| `emitters` | Where particles come from and how they behave and look. | none |
| `lights` | Light sources in the plane. | none |
| `medium` | What it does to the fog and the air: smoke, wind, shock waves. | none |
| `cost` | Priority and limits. | see below |

At least one emitter, light or medium event is needed.

With `obstacleRadius` set, Aether samples the distance to the first solid along 384 rays
from the origin. Choose a radius that covers the entire blast. This limits world sprites,
direct deposits of smoke, pushes and the positions of secondary lights. A static level can
reuse the distances while the camera moves. The survey approximates visibility from the
burst centre. Use particle collisions and contact emitters for actual movement along walls.
A nonrotating sprite anchored at the bottom (`anchor.y > 0.9`) widens under a low ceiling.
Use `layer: "front"` for purely optical glare and flashes. These sprites bypass the survey
and draw over the scenery. Screen-space sprites also skip the survey. Bouncing sprites
with attached trails follow their collision path, so a rebound can carry a fragment around
a corner. Aether keeps the position history on the CPU and draws the ribbon on the GPU.

### `parameters[]`

| Field | Meaning | Default |
| --- | --- | --- |
| `name` | Id, unique in the effect; used by bindings `{"param": name}`. | required |
| `default` | Value at creation. | required |
| `min`, `max` | Allowed range; values set outside are clamped and counted. | 0, 1 |
| `unit` | For people and tools only (`"m"`, `"1/s"`). | |
| `interpolation`, `easeSeconds` | `step`: a change applies at once; `linear` or `smooth`: over `easeSeconds`. | step, 0 |
| `tunable` | Shown to tuning tools. | true |

### `textures[]`

A static picture is a 1 x 1 grid. A flipbook is a regular grid of cells read by rows (or columns).

| Field | Meaning | Default |
| --- | --- | --- |
| `id`, `path` | Id; PNG below the asset folder. | required |
| `columns`, `rows` | The grid. The picture's width and height must divide by them. | 1, 1 |
| `first`, `frames` | First valid cell and how many: `first + frames <= columns * rows`. Cells after them are never read. | 0, all |
| `order` | `rows` (index = row * columns + column) or `columns`. | rows |
| `colourSpace` | `srgb` or `linear`: how colour is stored. | srgb |
| `alpha` | `straight` or `premultiplied`: how alpha is stored. Applied once. | straight |
| `padding` | Guard pixels inside each cell, against bleeding of neighbours; limits the coarsest mip. | 0 |
| `maxMip` | Coarsest mip level allowed; -1: from the padding. | -1 |
| `sharp` | Nearest sampling (pixel art). | false |
| `emission`, `density`, `occlusion` | Optional maps of the same grid and timing: what emits, fills the fog, blocks light. | none |

### `emitters[]`

| Field | Meaning | Default |
| --- | --- | --- |
| `id` | Id within the effect; events name emitters by it. | required |
| `shape` | `{"kind": "point" / "segment" / "disc" / "box", "offset", "to", "radius", "halfSize", "edgeOnly"}`. | a point |
| `space` | `world`: born at the effect, then free (smoke stays when the torch moves). `local`: follows the effect. `screen`: drawn relative to the view, puts nothing into the plane. | world |
| `start`, `duration`, `loop` | When its cycle begins, how long it is (0: never ends), whether it repeats. | 0, 0, false |
| `rate` | Births per second, continuous; fractions carry over between steps. | 0 |
| `bursts` | `[{"at": seconds into the cycle, "count": range}]`, each once per cycle. | none |
| `spawnedOnly` | Emits only when an event asks. | false |
| `particle`, `render`, `events` | Below. | |

### `particle`

| Field | Meaning | Default |
| --- | --- | --- |
| `lifetime` | Seconds (range). | 1 |
| `speed`, `directionDeg`, `spreadDeg` | At birth: m/s (range), mean direction, full width of the cone. | 0, -90 (up), 0 |
| `inheritVelocity` | Share of the effect's (or the triggering particle's) velocity. | 0 |
| `acceleration` | m/s², e.g. `[0, 9.8]`. | `[0, 0]` |
| `drag` | 1/s, stable for any step. | 0 |
| `followMedium` | 1/s: how fast its velocity becomes the air's. | 0 |
| `rotationDeg`, `spinDeg` | At birth (range), per second (range). | 0, 0 |
| `collision` | `none`, `die`, `bounce`, `stick` against what the game marks solid. | none |
| `restitution`, `friction` | Bounce: kept share of the speed into the surface, lost share along it. | 0.3, 0.2 |
| `size` | Metres across (range). | 0.1 |
| `sizeOverLife`, `alphaOverLife` | Multipliers (curves). | 1 |
| `colourOverLife` | Colour multiplier (curve of `[r, g, b]`). | white |
| `emissionOverLife` | Light into the plane, times colour: lights the fog around it. | none |
| `densityOverLife` | Density put into the medium per second over its area: smoke. | none |
| `occlusionOverLife` | Coverage 0 to 1 blocking light: debris that casts shadows in the fog. | none |

### `render`

| Field | Meaning | Default |
| --- | --- | --- |
| `kind` | `sprite`, `trail` (a ribbon through recent positions), `beam` (along a line the game sets, without one along the emitter's `segment`, fading at both ends), `none`. | sprite |
| `texture` | Id of a texture; without one a soft round dot. | dot |
| `anchor` | Point of the picture on the particle, 0 to 1. | `[0.5, 0.5]` |
| `blend` | `premultiplied` (covers what is behind) or `additive` (adds light, covers nothing). | premultiplied |
| `layer`, `order` | `behind`, `inside` or `front` of the fog; order within the layer, smaller first. | inside, 0 |
| `group` | `sharp` (full resolution: sparks) or `soft` (lower: smoke, flames). Soft and sharp of one `order` are drawn soft first. | sharp |
| `animation` | `{"clock": "fps" / "lifetime", "fps", "end": "loop" / "hold" / "once", "phase", "randomPhase", "interpolate"}`. | 24 fps, loop |
| `emission`, `density`, `occlusion` | Which part of the picture puts light, density or occlusion into the plane: `"alpha"`, `"luminance"`, `"red"`, `"green"`, `"blue"`, `"map"` (the texture's map), or `{"from": ..., "scale": k}`. | none |
| `onlyThroughMedium` | Draw nothing directly: seen only as the fog it fills. | false |
| `bloomScale` | Share of its colour that may bloom; its light in the fog stays. | 1 |
| `importance` | 0 to 1: what lower quality keeps longest. | 1 |
| `trailStrength` | On a sprite, add a fading ribbon along its actual path, including bounces. Sets the fraction of the sprite colour at the tip, from 0 to 1. | 0, disabled |
| `trailPoints`, `trailSeconds`, `width` | Trails and beams: points kept (at most 64), longest age, width in metres. | 16, 0.25, 0.05 |
| `softness` | Trails and beams: the share of the half width over which the edge fades smoothly. 0 is a band with a sharp edge, 1 a soft glow brightest in the middle. | 0 |

A flame whose picture already glows: `"bloomScale": 0.3` and `"emission": "luminance"` keep its light in
the fog while the bloom stays modest. A dark smoke sprite that also fills the medium would darken twice;
use `"onlyThroughMedium": true` or let the sprite be light.

### `events[]` of an emitter

| Field | Meaning | Default |
| --- | --- | --- |
| `on` | `birth`, `death`, `contact` of its particles, or `time` (at `at` seconds into the cycle). | death |
| `emitter` or `effect` | Exactly one: particles of another emitter of this effect, or another effect by id. | required |
| `count` | Particles per trigger (range). | 1 |
| `probability` | Chance per trigger. | 1 |
| `delay` | Seconds. | 0 |
| `maxPerSecond` | Most triggers that fire per second; 0: no limit. | 0 |
| `inheritVelocity` | Share of the triggering particle's velocity. | 0 |

Chains of events may not lead back to where they began, within an effect or across effects. Depth,
children and events per step are limited by `cost`.

### `lights[]`

| Field | Meaning | Default |
| --- | --- | --- |
| `id` | Id within the effect. | required |
| `shape`, `offset`, `to`, `radius`, `halfSize` | `disc`, `segment` or `box` around the effect. | disc, 0.1 m |
| `colour`, `intensity` | Linear colour; power (a number or a binding). A receiver 1 m away in open space gets intensity / 2π. | white, 1 |
| `overTime`, `start`, `duration` | Multiplier curve over its time; 0 duration: while the effect plays. | 1, 0, 0 |
| `directional`, `directionDeg`, `apertureDeg` | A light in an opaque housing open over the aperture: a lamp's beam. | false, 0, 180 |
| `followEmitter` | Sits on that emitter's place. | |
| `opaque` | Its surface blocks light coming from elsewhere. | false |
| `alsoIn3D` | Meant for the renderer's 3D lights too, at the same place, colour and time (not passed on yet). | false |

### `medium[]`

| `kind` | What it does |
| --- | --- |
| `puff` | Adds `amount` of density once over `radius`. |
| `source` | Adds `amount` per second over `radius` for `duration` (0: while playing). |
| `hollow` | Removes a share `amount` (0 to 1) of the density once. |
| `impulse` | Pushes the air outwards once, `amount` m/s at the centre. |
| `shockwave` | A ring running out at `speed` to `radius`, `width` wide, pushing with `amount` m/s. |
| `wind` | Pushes with `amount` m/s along `directionDeg` within `radius`. |
| `vortex` | Turns the air around the centre with `amount` m/s. |

Common fields: `offset`, `at` (seconds after the start), `duration`, `radius`, `followEmitter`. Smoke an
effect puts into the medium stays when the effect ends or is killed, and fades by the medium's own rules.

### `cost`

| Field | Meaning | Default |
| --- | --- | --- |
| `priority` | 0 essential (never thinned, takes the place of decorative particles when full) to 3 decorative. | 2 |
| `maxParticles` | Most of its particles alive at once. | 1000 |
| `maxDepth`, `maxChildren`, `maxEventsPerStep` | Limits of events: generations, total children, triggers per step. | 2, 512, 64 |
| `reach` | Metres from its origin it can matter. | 4 |
| `offscreen` | `simulate`, `pause` or `cull` outside the simulated area. | simulate |
| `mayThin`, `mayStepFrames` | Lower quality may keep fewer of its particles, may drop flipbook blending. | true, true |
| `stopSeconds` | After a gentle stop, longest time before what is left is removed. | 3 |

## Working with an AI tool in the editor

1. Describe the effect to the tool. Give it this file and the schema; ask for one JSON file in the game's
   asset folder.
2. Run `aether-validate --assets <asset folder> <file>`. Each problem names the effect, the field (a JSON
   pointer such as `/emitters/0/particle/lifetime`), what was there and what was expected: hand the lines
   back to the tool as they are.
3. In the running game or a preview, `EffectLibrary::stageFile` and the next frame's commit replace the
   effect. A refused file leaves the last valid version playing and keeps the refusal for the report.
   Playing instances switch to the new version when its layout is the same, and finish with the old one
   otherwise (a preview may restart them instead).
4. To look at one moment again: reset the effect with the same seed and run the same fixed steps; the
   same seed replays the same births however the frames divide the time.
