# model

3D models as plain data, and reading them from files. A `Model` is one mesh of skinned triangles with
its materials, its images (encoded PNG or generated RGBA8) and its joints — what a character skin, a held item or any
other modelled thing is once it is loaded or generated. No GPU objects here: `render` draws a `Model`,
generators in `procgen` build one, tools inspect one.

| Header | Gives you |
| --- | --- |
| `prkos/model/model.hpp` | `Model`, `Vertex`, `Part`, `Material`, `Image`, `Joint`; `Palette` (one matrix per joint): `restPalette`, `paletteFor`, `skinned`; `measure`, `computeNormals`, `computeTangents` |
| `prkos/model/gltf.hpp` | `loadGlb`, `parseGlb`: a glTF 2.0 binary file as a `Model` |

Depends on: `math` (JSON privately). Target: `prkos::model`.

## Example

```cpp
#include "prkos/model/gltf.hpp"

using namespace prkos::model;

Model bat = loadGlb(assets / "items/bat/skins/design-b/model.glb");
std::vector<prkos::math::Affine> world(bat.joints.size());
world[0] = prkos::math::Affine::translation({1.2, 0.9, 0});      // where its one joint is now
Palette palette = paletteFor(bat, world);                        // hand this and the model to the renderer
```

## What a file may contain

glTF 2.0 binary (`.glb`) with everything embedded: triangle meshes with positions, optional normals,
tangents and one set of texture coordinates; one skin with up to 255 joints and four influences per
vertex; metallic-roughness materials with base colour, normal, metallic-roughness, occlusion and
emissive images as PNG. Missing normals and tangents are computed. Everything in the scene becomes one
model in glTF's space (metres, +Y up): meshes that are not skinned are placed by their nodes and follow
the joint they hang from, or a joint `root` when they hang from none — so a model without a skeleton
has exactly one joint and is drawn like any other.

Refused with a message naming the reason: external buffers or images, sparse accessors, primitives that
are not triangle lists, required extensions, a second skin. The loader skips morph targets, cameras
and lights. It averages vertex colours (`COLOR_0`) into a copy of the primitive's material.

Animations are skipped by default. Pass a `RotationRange` to load the LINEAR joint rotations of one
named animation. For example, `loadGlb(file, {"Look", 0.25, 1.75})` maps that interval in seconds to
phases 0 through 1. `Joint::rotationAt(phase)` gives the local rotation relative to the bind pose.
The rig supplies the phase and decides which joints take those keys. Translation and scale stay with
the rig.
