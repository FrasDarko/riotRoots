#version 450
#extension GL_GOOGLE_include_directive : require
// A triangle of the buildings set into the terrain (building.vert), in the colour it was lit with, less what
// the sun's shadows take: those rock, rooms, models and the buildings themselves cast on the shadow lattice
// (shadow.glsl). A shadow takes the rock's share of the sun's light (Light::light) and leaves the ambient.
layout(location = 0) in vec4 shade; // Alpha: the share of the colour that is the sun's light.
layout(location = 1) in vec2 positionM;
layout(location = 4) in float z;
layout(location = 0) out vec4 pixel;
layout(set = 2, binding = 0) uniform sampler2D castShadow;   // The sun's softened shadow.
layout(set = 2, binding = 1) uniform sampler2D latticeDepth; // Far where empty.
layout(set = 3, binding = 0, std140) uniform Light {
    vec4 lattice;     // The shadow lattice: its corner in level metres, texels per metre, 1 when it is cast.
    vec4 latticeSize; // Its texels in use.
    vec4 light;       // The level's light, as the rock takes it; z: how much of the sun's a shadow takes.
};
#include "shadow.glsl"
void main() {
    float sunCast;
    vec4 lampCast; // The buildings take no light from lamps, so no shadow of theirs either.
    latticeShadows(castShadow, castShadow, latticeDepth, lattice, latticeSize.xy, positionM, z, false, sunCast,
                   lampCast);
    pixel = vec4(shade.rgb * (1. - shade.a * light.z * sunCast), 1);
}
