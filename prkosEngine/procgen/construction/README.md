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
Preparation produces models for two resolutions and a depth-sorted front-facing triangle list in
the XY plane with baked colours. The latter is intended for small objects in a fixed side view.
It cannot reproduce arbitrary intersecting surfaces, changing lights or self-occlusion exactly.

Prepare off the drawing thread when the recipe or material changes. Upload models in the rendering
thread. Camera changes only select an existing representation. See Nursery's Library view for usage.
