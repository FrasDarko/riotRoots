# Crawler J

The default Crawler wears the lightweight export of the original Blender model. The mesh contains
25,150 triangles, 11 materials and one skin. Each rigid part follows one joint. The 39 joints from
the prototype retain their names, parents and neutral positions. Twenty more joints operate the eyes
and their drives.

Eight surfaces share three embedded 2048 × 2048 PNG atlases with UVs and tangents. Base colour is
sRGB. Tangent-space normals and packed occlusion (R), roughness (G) and metallic (B) are linear.
Scratches expose metal through the enamel. Patina and mud build up on joints and claws. The glass,
core and dark pupils retain their original materials.

The `Crawler Look` clip contains a turn and its return. The game samples the outward stroke from
0.25 to 1.75 seconds (Blender frames 7 to 43 at 24 fps). The facing and gaze together set the time.
At rest the eyes rise into the middle of the stroke and swivel independently. The motion step
adds vertical travel, anticipation and recoil. On the move the eyes lead the turn. Each `stalk` swings on the bridge, its `gimbal` keeps
the visor upright and the `lamp` turns through the viewer. Each 18-tooth pinion sits above a 28-tooth
wheel. The two turn 154 and 99 degrees in opposite directions.

The `base` and `elbow` of each antenna lead the lens by different amounts. A `piston` on the elbow
slides inside a `sleeve` on the gimbal as the links bend. The `pupil` rotates the glass inside the
housing to keep the dark aperture and its bright reflection visible in profile.

The sphere and the two lenses use the GLB's emissive colours. The skin opts into a pulse driven by
the Crawler's clock and speed. The brackets and the sphere stay fixed to the chassis.

Run `seed-and-sprocket --crawler-skin prototype` to compare with the generated design.
