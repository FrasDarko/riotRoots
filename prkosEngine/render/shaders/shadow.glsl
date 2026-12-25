// The shadows cast on the GPU (prkos::paint::PainterlyRenderer): the sun's and the lamps' on the shadow
// lattice, softened, and the lattice's depth, sampled for a surface at `position` (the lattice's frame,
// metres) and `z` deep. `lattice` holds the lattice's corner in that frame, its texels per metre and 1 when
// it is cast; `size` its texels in use.

#include "latticeDepth.glsl"

// The sun's shadow there (`sun`, 0 to 1) and the lamps' (`lamp`, one in each channel): those of the four
// nearest texels, each by its distance and by how close its depth is to z, so that a shadow does not bleed
// across depth edges (the terrain painter's bilateral sampling).
void latticeShadows(sampler2D sunSoft, sampler2D lampSoft, sampler2D depth, vec4 lattice, vec2 size,
                    vec2 position, float z, bool lamps, out float sun, out vec4 lamp) {
    sun = 0.;
    lamp = vec4(0);
    if (lattice.w == 0.) {
        return;
    }
    vec2 f = clamp((position - lattice.xy) * lattice.z - .5, vec2(0), size - 1.001);
    ivec2 p = ivec2(f);
    vec2 t = f - vec2(p);
    vec4 weight = vec4((1. - t.x) * (1. - t.y), t.x * (1. - t.y), (1. - t.x) * t.y, t.x * t.y);
    const ivec2 corner[4] = ivec2[](ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 1));
    float sum = 0., closest = 1e30;
    int best = 0;
    for (int k = 0; k < 4; k++) {
        float zk = depthOf(texelFetch(depth, p + corner[k], 0).r);
        if (zk >= 1e29) {
            weight[k] = 0.;
            continue;
        }
        float dz = zk - z;
        weight[k] /= 1. + .5 * dz * dz;
        sum += weight[k];
        if (abs(dz) < closest) {
            closest = abs(dz);
            best = k;
        }
    }
    if (sum < 1e-4) {
        weight = vec4(0);
        weight[best] = 1.;
        sum = 1.;
    }
    for (int k = 0; k < 4; k++) {
        if (weight[k] > 0.) {
            sun += texelFetch(sunSoft, p + corner[k], 0).r * weight[k];
            if (lamps) {
                lamp += texelFetch(lampSoft, p + corner[k], 0) * weight[k];
            }
        }
    }
    sun /= sum;
    lamp /= sum;
}
