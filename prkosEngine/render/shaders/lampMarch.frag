#version 450
#extension GL_GOOGLE_include_directive : require
// The shadows the lamps cast on a texel of the shadow lattice: in channel i, 1 where the ray towards lamp i
// meets rock or a building in front of it. The sun's march (latticeMarch.glsl) towards a point: one
// texel per step, its depth changing in a straight line from the texel's to the lamp's, skipping 16 x 16 and
// 4 x 4 blocks whose nearest depth lies behind the ray all the way through them.
layout(location = 0) out vec4 shadow;
layout(set = 2, binding = 0) uniform sampler2D depth;
layout(set = 2, binding = 1) uniform sampler2D min4;
layout(set = 2, binding = 2) uniform sampler2D min16;
layout(set = 2, binding = 3) uniform sampler2D coarse;
layout(set = 3, binding = 0, std140) uniform Lamps {
    vec4 limits; // The bias, the nearest depth, the lattice's texels in use (x, y).
    vec4 frame;  // Metres per texel, metres per unit of depth, the view's rise, the number of lamps.
    vec4 lamps[4]; // Each: where it is drawn in texels, its depth, its reach in metres.
    vec4 focus; // Centre, inner radius and transition width. Negative width builds the half grid.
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
    if (focus.w < 0.) {
        here *= 2;
    }
    float z = depthOf(texelFetch(depth, here, 0).r);
    shadow = vec4(0);
    if (z >= EMPTY) {
        return;
    }
    float blend = 0.;
    vec4 farShadow = vec4(0);
    if (focus.w > 0.) {
        ivec2 cell = here / 2;
        float neighbour = depthOf(texelFetch(depth, cell * 2, 0).r);
        // Never borrow a sample across a depth discontinuity.
        if (abs(neighbour - z) * frame.y < frame.x) {
            blend = smoothstep(focus.z, focus.z + focus.w, distance(vec2(here) + .5, focus.xy));
            farShadow = texelFetch(coarse, cell, 0);
            if (blend >= 1.) {
                shadow = farShadow;
                return;
            }
        }
    }
    for (int i = 0; i < int(frame.w); i++) {
        shadow[i] = march(vec2(here) + .5, z, lamps[i]);
    }
    shadow = mix(shadow, farShadow, blend);
}
