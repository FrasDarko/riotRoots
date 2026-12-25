#version 450
#extension GL_GOOGLE_include_directive : require
// A coarser level of the shadow lattice's minimum depth: the nearest depth of each 4 x 4 block of the finer
// one, so that a ray skips a block nothing in which lies in front of it (shadowMarch.frag).
#include "latticeDepth.glsl"
layout(location = 0) out float nearest;
layout(set = 2, binding = 0) uniform sampler2D finer;
layout(set = 3, binding = 0, std140) uniform Size {
    vec4 size; // xy: the finer level's texels in use.
};
void main() {
    ivec2 base = ivec2(gl_FragCoord.xy) * 4, used = ivec2(size.xy);
    float z = 1e30;
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            ivec2 p = base + ivec2(x, y);
            if (all(lessThan(p, used))) {
                z = min(z, depthOf(texelFetch(finer, p, 0).r));
            }
        }
    }
    nearest = z;
}
