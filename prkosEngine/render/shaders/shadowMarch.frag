#version 450
// The shadow the rock casts on a texel of its shadow lattice: 1 where a ray towards the light meets rock
// in front of it. Step 4 of the terrain painter (prkos::terrain::paint), the same march: one texel per step,
// skipping 16 x 16 and 4 x 4 blocks whose nearest depth lies behind the ray. Rock, rooms and castings are
// solid behind their nearest depth; a model is not: where one is nearest, `back` holds the depth of its back
// faces (modelDepth.frag), and a ray that passes behind them goes on. With models the shadow of the rock and
// the rooms is known (`kept`): a ray from them goes all the way, and one from elsewhere looks only where it
// crosses the areas they lie in (`through`) as deep as they lie.
layout(location = 0) out float shadow;
layout(set = 2, binding = 0) uniform sampler2D depth;
layout(set = 2, binding = 1) uniform sampler2D min4;
layout(set = 2, binding = 2) uniform sampler2D min16;
layout(set = 2, binding = 3) uniform sampler2D back;
layout(set = 2, binding = 4) uniform sampler2D kept;
layout(set = 3, binding = 0, std140) uniform Ray {
    vec4 ray;    // The screen direction towards the light (unit), the depth it gains per texel, the bias.
    vec4 limits; // The nearest depth, the most steps, the lattice's texels in use (x, y).
    // x: 1 when models drew their back faces into `back` (FAR elsewhere); y: how many `through` there are;
    // z, w: the depths between which the models lie.
    vec4 thin;
    vec4 through[16]; // The models' areas, texels x0, y0, x1, y1 (the ends outside).
};
const float EMPTY = 1e29, FAR = 65504.;

// Whether the ray from `from` at depth `z` meets anything in front of it after `first` steps, up to `last`.
bool meets(vec2 from, float z, int first, int last) {
    vec2 size = limits.zw;
    vec2 f = from + float(first) * ray.xy;
    vec2 inverse = vec2(ray.x != 0. ? 1. / ray.x : 0., ray.y != 0. ? 1. / ray.y : 0.);
    float zr = z - float(first) * ray.z;
    for (int s = first; s < last;) {
        f += ray.xy;
        zr -= ray.z;
        s++;
        if (zr < limits.x - 1. || f.x < 0. || f.y < 0. || f.x >= size.x || f.y >= size.y) {
            return false;
        }
        ivec2 p = ivec2(f);
        float lim = zr - ray.w;
        int block = texelFetch(min16, p >> 4, 0).r >= lim ? 16 : texelFetch(min4, p >> 2, 0).r >= lim ? 4 : 0;
        if (block != 0) { // Nothing in this block for the ray: on to the last step still inside it.
            vec2 start = vec2(p & ivec2(-block));
            float tx = ray.x < 0. ? (start.x - f.x) * inverse.x : ray.x > 0. ? (start.x + block - f.x) * inverse.x : 1e9;
            float ty = ray.y < 0. ? (start.y - f.y) * inverse.y : ray.y > 0. ? (start.y + block - f.y) * inverse.y : 1e9;
            int n = min(int(ceil(min(tx, ty))) - 1, last - s);
            if (n > 0) {
                f += float(n) * ray.xy;
                zr -= float(n) * ray.z;
                s += n;
            }
            continue;
        }
        if (texelFetch(depth, p, 0).r < lim && (thin.x == 0. || lim < texelFetch(back, p, 0).r)) {
            return true;
        }
    }
    return false;
}

void main() {
    ivec2 here = ivec2(gl_FragCoord.xy);
    float z = texelFetch(depth, here, 0).r;
    shadow = 0.;
    if (z >= EMPTY) {
        return;
    }
    vec2 from = vec2(here) + .5;
    int steps = int(limits.y), areas = int(thin.y);
    if (areas == 0 || texelFetch(back, here, 0).r < FAR) {
        shadow = meets(from, z, 0, steps) ? 1. : 0.;
        return;
    }
    shadow = texelFetch(kept, here, 0).r;
    for (int i = 0; i < areas && shadow < .5; i++) {
        // the steps on which the ray lies within the area: between where it crosses its sides
        vec4 b = through[i];
        float enter = 0., leave = float(steps);
        if (ray.x != 0.) {
            float a = (b.x - from.x) / ray.x, c = (b.z - from.x) / ray.x;
            enter = max(enter, min(a, c));
            leave = min(leave, max(a, c));
        } else if (from.x < b.x || from.x >= b.z) {
            continue;
        }
        if (ray.y != 0.) {
            float a = (b.y - from.y) / ray.y, c = (b.w - from.y) / ray.y;
            enter = max(enter, min(a, c));
            leave = min(leave, max(a, c));
        } else if (from.y < b.y || from.y >= b.w) {
            continue;
        }
        if (ray.z > 0.) { // nearer than the models a ray passes them, and behind them they are not there
            enter = max(enter, (z - ray.w - thin.w) / ray.z);
            leave = min(leave, (z - ray.w - thin.z) / ray.z);
        }
        if (enter < leave && meets(from, z, max(int(ceil(enter)) - 2, 0), min(int(ceil(leave)) + 1, steps))) {
            shadow = 1.;
        }
    }
}
