#version 450
#extension GL_GOOGLE_include_directive : require
// The shadows the lamps cast on a texel of the shadow lattice: in channel i, 1 where the ray towards lamp i
// meets rock, a room or a casting in front of it. The sun's march (latticeMarch.glsl) towards a point: one
// texel per step, its depth changing in a straight line from the texel's to the lamp's, skipping 16 x 16 and
// 4 x 4 blocks whose nearest depth lies behind the ray all the way through them.
layout(location = 0) out vec4 shadow;
layout(set = 2, binding = 0) uniform sampler2D depth;
layout(set = 2, binding = 1) uniform sampler2D min4;
layout(set = 2, binding = 2) uniform sampler2D min16;
layout(set = 3, binding = 0, std140) uniform Lamps {
    vec4 limits; // The bias, the nearest depth, the lattice's texels in use (x, y).
    vec4 frame;  // Metres per texel, metres per unit of depth, the view's rise, the number of lamps.
    vec4 lamps[4]; // Each: where it is drawn in texels, its depth, its reach in metres.
};
#include "latticeMarch.glsl"

float march(vec2 f, float z, vec4 lamp) {
    vec2 to = lamp.xy - f;
    float behind = (lamp.z - z) * frame.y;
    vec3 metres = vec3(to * frame.x + vec2(0., frame.z * behind), -behind);
    if (lamp.w <= 0. || length(metres) >= lamp.w) {
        return 0.;
    }
    return latticeMeetsTowards(depth, min4, min16, f, z, lamp.xy, lamp.z, limits.x, limits.zw, limits.y) ? 1.
                                                                                                         : 0.;
}

void main() {
    ivec2 here = ivec2(gl_FragCoord.xy);
    float z = texelFetch(depth, here, 0).r;
    shadow = vec4(0);
    if (z >= EMPTY) {
        return;
    }
    for (int i = 0; i < int(frame.w); i++) {
        shadow[i] = march(vec2(here) + .5, z, lamps[i]);
    }
}
