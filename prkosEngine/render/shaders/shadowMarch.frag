#version 450
// The shadow the rock casts on a texel of its shadow lattice: 1 where a ray towards the light meets rock
// in front of it. Step 4 of the terrain painter (prkos::terrain::paint), the same march: one texel per step,
// skipping 16 x 16 and 4 x 4 blocks whose nearest depth lies behind the ray. Rock, rooms, castings and
// buildings are solid behind their nearest depth; a model is not: where one is nearest, `back` holds the depth of its back
// faces (modelDepth.frag), and a ray that passes behind them goes on.
layout(location = 0) out float shadow;
layout(set = 2, binding = 0) uniform sampler2D depth;
layout(set = 2, binding = 1) uniform sampler2D min4;
layout(set = 2, binding = 2) uniform sampler2D min16;
layout(set = 2, binding = 3) uniform sampler2D back;
layout(set = 3, binding = 0, std140) uniform Ray {
    vec4 ray;    // The screen direction towards the light (unit), the depth it gains per texel, the bias.
    vec4 limits; // The nearest depth, the most steps, the lattice's texels in use (x, y).
    vec4 thin;   // x: 1 when models drew their back faces into `back`.
};
const float EMPTY = 1e29;
void main() {
    ivec2 here = ivec2(gl_FragCoord.xy);
    vec2 size = limits.zw;
    float zr = texelFetch(depth, here, 0).r;
    shadow = 0.;
    if (zr >= EMPTY) {
        return;
    }
    vec2 f = vec2(here) + .5, inverse = vec2(ray.x != 0. ? 1. / ray.x : 0., ray.y != 0. ? 1. / ray.y : 0.);
    int steps = int(limits.y);
    for (int s = 0; s < steps;) {
        f += ray.xy;
        zr -= ray.z;
        s++;
        if (zr < limits.x - 1. || f.x < 0. || f.y < 0. || f.x >= size.x || f.y >= size.y) {
            break;
        }
        ivec2 p = ivec2(f);
        float lim = zr - ray.w;
        int block = texelFetch(min16, p >> 4, 0).r >= lim ? 16 : texelFetch(min4, p >> 2, 0).r >= lim ? 4 : 0;
        if (block != 0) { // Nothing in this block for the ray: on to the last step still inside it.
            vec2 start = vec2(p & ivec2(-block));
            float tx = ray.x < 0. ? (start.x - f.x) * inverse.x : ray.x > 0. ? (start.x + block - f.x) * inverse.x : 1e9;
            float ty = ray.y < 0. ? (start.y - f.y) * inverse.y : ray.y > 0. ? (start.y + block - f.y) * inverse.y : 1e9;
            int n = min(int(ceil(min(tx, ty))) - 1, steps - s);
            if (n > 0) {
                f += float(n) * ray.xy;
                zr -= float(n) * ray.z;
                s += n;
            }
            continue;
        }
        if (texelFetch(depth, p, 0).r < lim && (thin.x == 0. || lim < texelFetch(back, p, 0).r)) {
            shadow = 1.;
            break;
        }
    }
}
