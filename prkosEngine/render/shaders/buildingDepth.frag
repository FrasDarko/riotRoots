#version 450
#extension GL_GOOGLE_include_directive : require
// The depth of the buildings set into the terrain (building.vert), in the terrain's units, into the sun's
// shadow lattice (PainterlyRenderer): the depth test keeps the nearest. What is thin (a roof with windows:
// prkos::buildings::MeshVertex::thin) is marked (latticeDepth.glsl).
#include "latticeDepth.glsl"
layout(location = 2) in vec4 facing;
layout(location = 4) in float z;
layout(location = 5) in float thin;
layout(location = 0) out float depth;
void main() {
    if (facing.w == 0.) {
        discard; // a lamp cast into the building casts no shadow, neither its glass nor its metal (fixture.glsl)
    }
    depth = thin > .5 ? z + THIN : z;
}
