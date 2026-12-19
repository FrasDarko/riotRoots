#version 450
#extension GL_GOOGLE_include_directive : require
// The depth of a terrain tile painted as its surface (prkos::terrain::paint::Surface), in the scene's units,
// where the rock covers the texel and no building set into the terrain takes it (terrainCut.glsl): into the
// sun's shadow lattice (PainterlyRenderer), whose depth test keeps the nearest of rock, rooms and buildings.
// Drawn with terrain.vert over the lattice; where nothing covers a texel it keeps the clear value, far away.
// Compiled with BUILDINGS (rockCut.frag) it writes the depth alone, of the screen, for the buildings drawn
// against the rock. In the contact band the rock is tested as if it lay in front of the building, so that it
// covers the shell's edge, in the lattice as in the picture: the rock seen there takes the shadow of where it
// lies, as the rock beside it does.
layout(location = 0) in vec2 uv;
layout(location = 1) in vec2 positionM;
#ifndef BUILDINGS
layout(location = 0) out float depth;
#endif
layout(set = 2, binding = 0) uniform sampler2D geometry; // Sampled nearest: the depth is in z.
layout(set = 2, binding = 1) uniform sampler2D lighting; // Coverage in alpha.
layout(set = 2, binding = 2) uniform sampler2D cutField; // terrainCut.glsl, sampled texel by texel.
layout(set = 3, binding = 0, std140) uniform Tile {
    // x: the depth of the surface's zero (Shading::zMin); y: the target's nearest depth, z: one over the
    // depths it spans.
    vec4 zero;
};
layout(set = 3, binding = 1, std140) uniform Cut { // terrainCut.glsl
    vec4 cutFrame, cutSize, cutView;
};
#include "terrainCut.glsl"
void main() {
    if (texture(lighting, uv).a < .5) {
        discard;
    }
    float z = texture(geometry, uv).z * (65535. / 16.) + zero.x;
    int cut = rockCut(cutField, cutFrame, cutSize, cutView, positionM, z);
    if (cut == rockTaken) {
        discard;
    }
#ifndef BUILDINGS
    depth = z;
#endif
    if (cut == rockContact) {
        z = min(z, cutSize.z - 1.); // in front of the buildings' front
    }
    gl_FragDepth = clamp((z - zero.y) * zero.z, 0., 1.);
}
