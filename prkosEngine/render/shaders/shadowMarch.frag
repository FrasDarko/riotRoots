#version 450
#extension GL_GOOGLE_include_directive : require
// The shadow the rock, the rooms, the castings and the buildings cast on a texel of the shadow lattice: 1
// where a ray towards the light meets any of them in front of it. Step 4 of the terrain painter
// (prkos::terrain::paint), the same march (latticeMarch.glsl): one texel per step, skipping 16 x 16 and
// 4 x 4 blocks whose nearest depth lies behind the ray.
layout(location = 0) out float shadow;
layout(set = 2, binding = 0) uniform sampler2D depth;
layout(set = 2, binding = 1) uniform sampler2D min4;
layout(set = 2, binding = 2) uniform sampler2D min16;
layout(set = 3, binding = 0, std140) uniform Ray {
    vec4 ray;    // The screen direction towards the light (unit), how much nearer it comes per texel, the bias.
    vec4 limits; // The nearest depth, the most steps, the lattice's texels in use (x, y).
};
#include "latticeMarch.glsl"

void main() {
    ivec2 here = ivec2(gl_FragCoord.xy);
    float z = texelFetch(depth, here, 0).r;
    shadow = 0.;
    if (z >= EMPTY) {
        return;
    }
    shadow = latticeMeets(depth, min4, min16, vec2(here) + .5, z, ray.xy, -ray.z, ray.w, int(limits.y),
                          limits.zw, limits.x)
                 ? 1.
                 : 0.;
}
