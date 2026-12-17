# Seed & Sprocket Foundry — Material Pack V3

A room starts with a clean surface. Stain, damage and corrosion amounts control the appearance of later layers. The pack supplies 26 bases, five substrates, three corrosion materials, five repeating breakup fields and three sheets containing 48 individual stamps. The manifest lists the maps and physical extent of each asset. The existing V2 hardware supplies rivets, bolts, splices and caps placed by the level generator.

## Base inventory

| Family | Asset stems (all end in `-a`) | Physical extent | Final pixels | Finish |
| --- | --- | --- | --- | --- |
| Painted sheet | sheet-welded, sheet-riveted, sheet-corrugated | 5.12 × 5.12 m | 512 × 512 | Tintable enamel |
| Cast | cast-panel, cast-ribbed | 5.12 × 5.12 m | 512 × 512 | Tintable cast iron |
| Panel | rear-boards, rear-seam | 5.12 × 5.12 m | 512 × 512 | Tintable boards or standing-seam sheet |
| Ceramic | tile-square, tile-subway, tile-hex, tile-large | 2.56 × 2.56 m | 256 × 256 | Tintable glaze and grout |
| Plaster | plaster-lime, plaster-render | 2.56 × 2.56 m | 256 × 256 | Tintable mineral finish |
| Floor | floor-checker, floor-planks, floor-tiles, floor-concrete | 5.12 × 2.56 m | 512 × 256 | Natural steel, timber, tintable tile or concrete |
| Glass | glass-rolled, glass-wired, glass-clear | 2.56 × 2.56 m | 256 × 256 | Natural glass, with transmission |
| Strip | strip-flat, strip-riveted, strip-angle | 5.12 × 0.32 m | 512 × 32 | Natural steel |
| Profile | profile-moulding, profile-channel, profile-tee | 2.56 × 0.32 m | 256 × 32 | Tintable formed metal |

All substrates and corrosion finishes occupy 2.56 m square at 256 × 256. The corrosion finishes are `rust-surface-a` (fine orange oxide), `rust-scale-a` (thicker dark scale) and `patina-verdigris-a` (copper-alloy oxidation).

## Sampling and maps

At normal play zoom a metre spans roughly 108 screen pixels. Clean surfaces, exposed substrates, corrosion, chip boundaries, fine grime and narrow stamp features use 100 texels per metre. Broad stains use 50. The 256 × 256 blotch field therefore spans 5.12 m. The other four breakup fields span 2.56 m. Use each asset's `sizeM` to obtain its sampling frequency.

Repeat in both axes for surfaces, substrates, corrosion and breakup fields. Strips repeat along U with V clamped. Sample stamps within their own cell. Row zero is at the top. On floors and wood planks, U runs along the floor edge or plank length.

| Map | Interpretation |
| --- | --- |
| `albedo` | 8-bit RGB, sRGB. Paintable surfaces carry neutral painted values around 178. The layer preview uses `base / 178 × palette` in sRGB code values with petrol `#1F5A66`. Natural materials retain their own pigment. |
| `normal` | Linear RGB, OpenGL tangent space. Red points right, green points up the image and blue points out of the surface. The slopes come from the delivered height at its physical scale. |
| `height` | Linear 8-bit relief, rising from 0 to 255 over the asset's `reliefDepthM`. On damage stamps, 128 is the original surface, lower values cut into it and higher values form a burr. |
| `roughness` | Linear greyscale. Smooth glass and glaze use low values. Grout, wood fibres and mineral surfaces use higher values. |
| `metal` | Linear coverage of exposed conducting metal. An intact painted metal surface has zero coverage. The oxide and patina materials have dielectric surfaces. |
| `transmission` | Linear exterior-light transmission for glass. Pane joints and embedded wire attenuate it. |
| `id` | Linear categorical byte. Each element has a flat ID from 1 to 255. Joints use 0. Use nearest sampling when comparing IDs. The engine can derive distances to seams from ID boundaries and cavities from the relief. |
| `growth` | Linear order of appearance. High values appear first. |
| `tone` | Linear variation within a stain. 128 preserves the applied colour. Lower values darken it, including the rims of tide marks. |

## Revealed substrates

| Base | Outermost layer first |
| --- | --- |
| Painted sheet, cast iron, profiles, rear standing seam | `primer-oxide-a`, then `steel-bare-a` |
| Rear boards and floor planks | `wood-raw-a` |
| Wall ceramic, floor tiles and concrete floor | `backing-cement-a` |
| Lime plaster and coarse render | `brick-common-a` |
| Checker plate and steel strips | `steel-bare-a` |
| Glass | Crack stamps within the glass surface |

## Growth and stamps

For normalized values in [0, 1], compute coverage for every layer with

```glsl
covered = smoothstep(1 - amount, 1 - amount + 0.04, growth);
```

Increasing the amount advances the boundary of each feature. A zero pixel stays clear even at amount 1. In a shared breakup field, pits, flakes and scuff groups have separate origins and merge as their fronts reach each other. The chip field includes edge- and fastening-line clusters. The engine has the base-specific geometry for placing wear at actual corners, seams and fasteners.

| Sheet | Grid | Cell dimensions | Cell content, in row-major order |
| --- | --- | --- | --- |
| stains | 4 × 4 | 128 × 128 px, 2.56 × 2.56 m | 3 water tide marks, 3 soot blushes, 4 paint touch-ups, 3 splashes, 3 faded blotches |
| streaks | 8 × 2 | 32 × 128 px, 0.32 × 1.28 m | 6 rain streaks, 5 drip runs, 5 rust bleeds |
| damage | 4 × 4 | 128 × 128 px, 1.28 × 1.28 m | 4 chip clusters, 3 edge-chip runs, 3 scratch groups, 2 dents, 4 crack networks |

Use `centre` for free stamps, `top` for sloping or vertical trails and `bottom-edge` for runs of chipped paint along a ledge. Each cell has at least four clear texels around the feature. Tone and signed-height backgrounds are neutral at 128.

## Previews

`preview/layers.png` shows the same 1 m square at five settings for every base. The stain uses the blotch field and dark umber at 60% strength. Damage first reveals the outer substrate. A second substrate uses the same growth minus 0.15. Surface rust is gated by both rust coverage and revealed steel coverage. Glass uses one of the crack-network cells. Strip and profile samples occupy their actual 0.32 m width within the square.

`preview/breakup.png` shows each field repeated twice in each axis at amounts 0.25, 0.5, 0.75 and 1. Each stamp preview shows the cell grid, the source channels and the same four amounts. The upper row shows coverage. The lower row shows tone or signed height applied against neutral grey.

## Production tolerances

Module counts close on the physical repeat. Corrugations have 67 waves per 5.12 m (7.64 cm pitch) across six 85.3 cm sheets. Standing seams have a 51.2 cm pitch. Square wall tiles use 13 courses per 2.56 m (19.69 cm). Subway tiles retain the explicitly requested smaller format, with 26 courses and a running bond of 9.85 × 19.69 cm. Floor tiles use 42.67 cm squares. Planks average 15.06 cm wide. Common brick uses a repeating 21.33 × 6.40 cm bond. Joint ID cores span at least two texels, with soft shoulders in the relief. Tiny brush marks are filtered into the final pixel grid.

## Old coats and brushwork

Choose one of `coats-a`, `coats-b` and `coats-c` per room. Each has three independent growth fields and one shared `tone` map for the old paint. `coat1` exposes the paint immediately below the top coat. `coat2` and `coat3` expose successively older paint. Roughly a third of the deeper patches start inside a patch of coat 1, leaving a rim as they grow. All paint maps are linear 8-bit greyscale. They repeat in both axes over 5.12 × 5.12 m at 512 × 512 texels (100 px/m). Sample them in surface metres, even on smaller base tiles.

The base's `brushwork` field selects a map from `brushwork-a` for the top coat.

| Paintable base family or asset | Brushwork |
| --- | --- |
| `painted-sheet`, `cast`, `profile`, `rear-seam-a` | `horizontal` |
| `rear-boards-a` | `vertical` |
| `ceramic`, `plaster`, `floor-tiles-a` | `dabs` |

The directional strokes are 10–40 cm long and 2–6 cm wide. Dabs run 3–10 cm in all directions. Old paint uses shorter strokes of 5–20 cm, with direction changing in local groups. `brushwork-a.mottle` varies the value over 30–150 cm on every coat. Keep it aligned across layers.

Tone code 128 is neutral. Darker codes lower the value and lighter codes raise it. Stroke maps centre on 128 with a standard deviation of about 30 codes, or about 20 for mottle. Use normalized samples for growth and tone. The unlit previews use sRGB code values for the base and palette colours.

```text
factor(t, s) = 1 + s * (t - 0.5)
C(g) = smoothstep(1 - amount, 1 - amount + 0.04, g)
broad = factor(mottle, 0.4)
colour = paint * (base / 178) * factor(brushwork, 0.6) * broad
for k in 1, 2, 3:
    old = palette[k] * factor(tone, 0.6) * broad
    colour = mix(colour, old, C(coat[k]))
```

High growth values appear first and zero stays clear. The deepest exposed coat wins. The mean of `C(max(coat1, coat2, coat3))` tracks `amount` within 3 percentage points from 0.1 to 0.9. For `Ck = C(coat[k])`, sum the visible weights `C1 * (1 - C2) * (1 - C3)`, `C2 * (1 - C3)` and `C3` over the tile. Divide each sum by their combined total. The target shares are 50%, 30% and 20% respectively, each within 8 percentage points.

`preview/coats.png` follows a fixed 2.56 m square per variant from sparse flakes at 0.05 through exposed islands of the top coat at 0.75 to full wear at 1. `preview/brushwork.png` isolates each tone map from `brushwork-a` at 1 m and 5.12 m. `preview/match.png` pairs V2 and V3 at the same scale. The V2 manifest supplies the palettes except for coats 2–3 of `ceramic-ivory-a` and coats 1–3 of `plaster-cream-a`. Those preview colours come from the corresponding V2 master images.
