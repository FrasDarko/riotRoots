#version 450
// The shadows the lamps cast on a texel of the shadow lattice: in channel i, 1 where the ray towards lamp i
// meets rock, a room or a casting in front of it. The sun's march (shadowMarch.frag) towards a point: one
// texel per step, its depth changing in a straight line from the texel's to the lamp's, skipping 16 x 16 and
// 4 x 4 blocks whose nearest depth lies behind the ray all the way through them. A ray passes behind a model
// as the sun's does (`back`).
layout(location = 0) out vec4 shadow;
layout(set = 2, binding = 0) uniform sampler2D depth;
layout(set = 2, binding = 1) uniform sampler2D min4;
layout(set = 2, binding = 2) uniform sampler2D min16;
layout(set = 2, binding = 3) uniform sampler2D back;
layout(set = 3, binding = 0, std140) uniform Lamps {
    vec4 limits; // The bias, the nearest depth, the lattice's texels in use (x, y).
    vec4 frame;  // Metres per texel, metres per unit of depth, the view's rise, the number of lamps.
    vec4 lamps[4]; // Each: where it is drawn in texels, its depth, its reach in metres.
    vec4 thin;     // x: 1 when models drew their back faces into `back`.
};
const float EMPTY = 1e29;

// Whether the nearest depth of the block of `size` texels around the ray at `f` lies behind it all the way
// through the block, and if so in `n` the steps to its last texel.
bool clear(sampler2D level, int size, vec2 f, vec2 step, vec2 inverse, float z, float dz, int left, out int n) {
    ivec2 p = ivec2(f);
    vec2 start = vec2(p & ivec2(-size));
    float tx = step.x < 0. ? (start.x - f.x) * inverse.x : step.x > 0. ? (start.x + size - f.x) * inverse.x : 1e9;
    float ty = step.y < 0. ? (start.y - f.y) * inverse.y : step.y > 0. ? (start.y + size - f.y) * inverse.y : 1e9;
    n = min(int(ceil(min(tx, ty))) - 1, left);
    float deepest = max(z, z + float(max(n, 0)) * dz);
    return texelFetch(level, p / size, 0).r >= deepest - limits.x;
}

float march(vec2 f, float z, vec4 lamp) {
    vec2 to = lamp.xy - f;
    float behind = (lamp.z - z) * frame.y, length2d = length(to);
    vec3 metres = vec3(to * frame.x + vec2(0., frame.z * behind), -behind);
    if (lamp.w <= 0. || length(metres) >= lamp.w || length2d < 1.) {
        return 0.;
    }
    vec2 step = to / length2d, inverse = vec2(step.x != 0. ? 1. / step.x : 0., step.y != 0. ? 1. / step.y : 0.);
    float dz = (lamp.z - z) / length2d;
    int steps = int(length2d);
    for (int s = 0; s < steps;) {
        f += step;
        z += dz;
        s++;
        if ((dz <= 0. && z < limits.y - 1.) || f.x < 0. || f.y < 0. || f.x >= limits.z || f.y >= limits.w) {
            break;
        }
        int n;
        if (clear(min16, 16, f, step, inverse, z, dz, steps - s, n) ||
            clear(min4, 4, f, step, inverse, z, dz, steps - s, n)) {
            if (n > 0) { // Nothing in this block for the ray: on to the last step still inside it.
                f += float(n) * step;
                z += float(n) * dz;
                s += n;
            }
            continue;
        }
        if (texelFetch(depth, ivec2(f), 0).r < z - limits.x &&
            (thin.x == 0. || z - limits.x < texelFetch(back, ivec2(f), 0).r)) {
            return 1.;
        }
    }
    return 0.;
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
