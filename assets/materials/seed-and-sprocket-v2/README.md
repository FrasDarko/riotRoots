# Seed & Sprocket Foundry — Material Pack V2: hardware

42 hardware sprites, supplied as individual map PNGs: the rivets, bolts, joint plates and shoes the
level generator places on rooms. The manifest gives each sprite's physical dimensions, relief depth,
priority and map paths. The pack's repeating surfaces were replaced by the layered pack in
`../seed-and-sprocket-v3`.

| Family | Assets | Sampling |
| --- | ---: | --- |
| Rivets and bolts | 4 rivets and 2 bolts | Centre pivot, clamped UVs |
| Splices and caps | 12 standard, 6 long, 6 tall, 12 caps | Centre pivot, clamped UVs |

Sprites are stored at 400 pixels per world metre and never reduced.

## Maps

Read albedo as sRGB, with straight alpha and at least two transparent pixels around the silhouette.
Read every other map as linear data. Height increases from black to white. Normals follow the height
gradient in OpenGL tangent space, with green pointing up the image. Lower roughness gives a smoother
finish. The brass mask measures exposed metal coverage, including iron and steel.
