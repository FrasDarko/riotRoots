# RIOT ROOTS Foundry — Material Pack V2

101 materials and hardware sprites, supplied as 481 individual map PNGs. Each asset has a newly generated albedo. The manifest gives its physical dimensions, relief depth, repeat mode, priority and map paths.

Repeating surfaces are stored at 200 pixels per world metre, the resolution the renderer draws them at: it reduces anything finer than 256 texels per metre by halving, so these files give the same image as the 400 px/m masters, decode several times faster and take a quarter of the space. The masters were reduced with the renderer's own 2 × 2 box filter and are kept outside the repository, in `assets/reference/materials/riot-roots-v2-master`. Hardware sprites are never reduced and stay at 400 px/m.

| Family | Assets | Sampling |
| --- | ---: | --- |
| Enamel and painted cast iron | 9 each | 5.12 m square, both axes |
| Rear wall panels | 5 | 5.12 m square, both axes |
| Ceramic and plaster | 6 each | 2.56 m square, both axes |
| Floor | 6 | 5.12 × 2.56 m, U along the floor edge |
| Glass | 6 | 2.56 m square, both axes |
| Metallic strips | 5 | 5.12 × 0.32 m, U only |
| Painted profiles | 7 | 2.56 × 0.32 m, both axes |
| Rivets and bolts | 4 rivets and 2 bolts | Centre pivot, clamped UVs |
| Splices and caps | 12 standard, 6 long, 6 tall, 12 caps | Centre pivot, clamped UVs |

## Maps

Read albedo as sRGB. Hardware uses straight alpha, with at least two transparent pixels around the silhouette. Read every other map as linear data. Height increases from black to white. Normals follow the height gradient in OpenGL tangent space, with green pointing up the image. Lower roughness gives a smoother finish. The brass mask measures exposed metal coverage, including iron and steel. Transmission measures exterior light passing through glass.

## Previews

The overview and priority-one sheets show repeating surfaces twice in each axis, strips twice lengthwise, and individual hardware sprites. The comparison sheet pairs each shared asset ID at equal physical extents, with V1 on the left and V2 on the right.

## Production tolerances

Sheet and slab dimensions describe the intended module. Individual painted joints vary in width and pitch. Chip counts, stain coverage and patina coverage are visual estimates. The technical maps follow features in the painted colour image. The previews show unlit albedo. In-engine lighting and installation are part of the subsequent integration pass.
