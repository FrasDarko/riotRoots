# Construction

`prkos::construction` builds deterministic 3D surfaces, their materials and a fixed-side projection.
It depends on math and model. The JSON reader is private. The module has no renderer, SDL or clock.

- [mesh.hpp](include/prkos/procgen/construction/mesh.hpp) contains the rings, loft, surfaces of
  revolution, sphere, rods, torus, convex hull and prism used to make figures. Adjacent rings of a
  loft share vertices. ModelBuilder smooths normals at shared vertices up to the crease angle.
  Appending separate patches preserves their boundaries.
- [library.hpp](include/prkos/procgen/construction/library.hpp) holds the compiled generators,
  editable parameters and material references. The built-ins are a rounded profile of revolution,
  a loft and an ellipsoid. Length, radius and bend are in metres, twist and crease in degrees.
  The three width multipliers control a quadratic profile from base to tip. By default, depth
  compression precedes twist and bend. Recipes can omit or reorder these modifiers.
  Ruffle is optional. Its transverse waves and width changes scale with distance from
  the base. Both faces move together. The 16-step version omits the finer harmonics.
  The modifier changes existing points before normal generation and adds no triangles.
  Lobes scales each side of the width profile independently, leaving the central strip
  intact. Count ranges from 1 to 8 per side, depth from 0 to 0.9 and stagger from
  -0.5 to 0.5 periods. Positive and negative stagger mirror each other. The built-in
  generators sample more longitudinal sections when needed. Reduced meshes retain
  the broad outline without the narrow incisions. Zero depth uses the original sampling.
  A generator returns points in metres along +Y and binds them to joint 0.

```cpp
namespace c = prkos::construction;
c::Library library;
auto materials = c::loadMaterials(assets / "materials/surfaces.json");
auto recipe = c::loadRecipe(assets / "vegetation/leaf.construction.json", library, materials);
auto prepared = library.prepare(recipe, materials);
```

Register a new compiled function with `library.registerShape("name", function)` before sharing the
library between workers. It takes a const Recipe and an integer resolution, and returns a Patch.
Duplicate or unknown names are errors. Store a recipe with `saveRecipe` and load it with `loadRecipe`.
These files contain shared names and editable parameters. A change to a generator or a material
applies on the next preparation. Plant v4 and the baked vegetation library retain their own schemas.

The material table contains base and tip sRGB colours, roughness and metallic response. An optional
greyscale tone map controls the strength of the local variation. The caller supplies decoded bytes.
Optional pigment layers place a coloured spot near the base and veins across the surface.
Recipes can also store an ordered `stack` of up to 32 layers and optional `anatomy`.
Channels are colour, height, roughness and thickness. Replace, multiply, screen and overlay
operate on the selected channel through an all, edge, base, tip, center, veins or noise mask.
Scalar values use the first component. The noise mask samples the caller's tone map.
Pinnate veins use the same phase as Lobes. Parallel veins follow the local longitudinal axis.
Ring coordinates are assigned before deformation and carried through vertex splits.
Both 3D resolutions can share one map set. Missing layers
default to zero strength and full opacity. The flat preview samples the same pigment
function at its vertices. Alpha blending is available in the 3D renderer.
Preparation produces models for two resolutions and a depth-sorted front-facing triangle list in
the XY plane with baked colours. The latter is intended for small objects in a fixed side view.
It cannot reproduce arbitrary intersecting surfaces, changing lights or self-occlusion exactly.

Prepare off the drawing thread when the recipe or material changes. Upload models in the rendering
thread. For dynamic detail call `prepare(recipe, materials, tone, resolution, false)` to
skip embedded maps, cache by `mapRecipe(recipe)` and size within a single material and tone
library, and call `bake` for missing sets. The packed linear texture uses red for thickness,
green for roughness and blue for the metallic multiplier. A three-row height buffer supplies
central differences for the normal map. See Nursery's Library view for usage.
