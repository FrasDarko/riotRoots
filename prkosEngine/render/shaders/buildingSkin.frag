#version 450
#extension GL_GOOGLE_include_directive : require
// The relief of the skin of the buildings' material: prkos::buildings::reliefAt() of
// prkosEngine/procgen/buildings/src/material.cpp, step by step; change both. A pass over the triangles of the
// buildings (building.vert) as the level's view draws them, into texels fixed in the level, which the renderer
// keeps: the view only ever moves over them, so a texel is worked out once and building.frag looks it up.
// With NONE a pass without triangles (fullscreen.vert) that leaves texels without relief.
layout(location = 0) out vec4 texel; // The slope in space (x right, y down, z back) over its range.
#ifdef NONE
void main() {
    texel = vec4(vec3(128. / 255.), 1);
}
#else
layout(location = 0) in vec3 materialAt;
layout(location = 2) in vec4 facing;
layout(location = 3) in vec4 settledThere; // z: the clean ceramic of a window or a lamp, which have no such skin.
// Metres. Of the large cells' network and the fine crackle's (ReliefSizes): one over the cells' size, how far
// their borders are displaced, one over the waves of that, the reach.
layout(set = 3, binding = 0, std140) uniform Skin {
    vec4 cellNet, crackleNet;
    vec4 cellRelief; // How far from a border a cell has sunk and how deep; its cracks' half width and depth.
    vec4 crackle;    // The fine cracks' half width and depth; what the large ones keep where none are; steepest.
    vec4 zones;      // One over their size, the threshold, half the width of their edge; the finest step.
    vec4 fading;     // From and to which share of a cell a texel takes a network away.
    uvec4 seeds;     // Of the material; added to its noises' for the cells, the crackle and the zones.
};
#include "spaceNoise.glsl"
// A point strewn into the cube `cube` of the sixty-four round a place, from that place, which lies at `f`.
vec3 pointIn(ivec3 cube, ivec3 first, vec3 f, uint seed) {
    return vec3(cube) + .5 + .35 * randomAt(first + cube, seed) - f;
}
// The nearest border between two cells: the way straight from it, and in w how far it is, in cells. Only the
// points that can matter are worked out: `gap` holds, by axis, the squares of how far the part of each cube
// its point may lie in is at least.
vec4 borderAt(vec3 q, float reach, uint seed) {
    vec3 corner = floor(q - .5) - 1.;
    ivec3 first = ivec3(corner);
    vec3 f = q - corner;
    const vec4 from = vec4(.15, 1.15, 2.15, 3.15);
    mat3x4 gap;
    for (int axis = 0; axis < 3; axis++) {
        vec4 g = max(max(from - f[axis], f[axis] - from - .7), 0.);
        gap[axis] = g * g;
    }
    // The nearest point: mostly one of the eight cubes in the middle.
    float least = 1e9;
    vec3 nearest = vec3(0);
    for (int n = 0; n < 8; n++) {
        vec3 v = pointIn(1 + (ivec3(n, n >> 1, n >> 2) & 1), first, f, seed);
        float d = dot(v, v);
        if (d < least) {
            least = d;
            nearest = v;
        }
    }
    if (least > .4225) { // .65 squared: the others are further
        for (int n = 0; n < 64; n++) {
            ivec3 cube = ivec3(n, n >> 2, n >> 4) & 3;
            if (gap[0][cube.x] + gap[1][cube.y] + gap[2][cube.z] < least) {
                vec3 v = pointIn(cube, first, f, seed);
                float d = dot(v, v);
                if (d < least) {
                    least = d;
                    nearest = v;
                }
            }
        }
    }
    vec4 border = vec4(0, 0, 0, reach);
    float within = sqrt(least) + 2. * reach;
    within *= within;
    for (int z = 0; z < 4; z++) {
        for (int y = 0; y < 4; y++) {
            float row = gap[2][z] + gap[1][y];
            if (row >= within) {
                continue;
            }
            for (int x = 0; x < 4; x++) {
                if (row + gap[0][x] >= within) {
                    continue;
                }
                vec3 v = pointIn(ivec3(x, y, z), first, f, seed), between = nearest - v;
                float apart = dot(between, between);
                if (apart < 1e-6) {
                    continue; // the nearest itself
                }
                float perApart = inversesqrt(apart), d = .5 * (dot(v, v) - least) * perApart;
                if (d < border.w) {
                    border = vec4(between * perApart, max(d, 0.));
                }
            }
        }
    }
    return border;
}
// The same in metres at `at` (turned), with the displacement; `away`: the distance's gradient there.
float networkAt(vec3 at, vec4 net, float within, uint seed, out vec3 away) {
    mat3 slopes;
    vec3 q = at + net.y * valueNoise(at * net.z, seed + 11u, slopes);
    vec4 border = borderAt(q * net.x, within * net.x, seed);
    away = (border.xyz + net.y * net.z * (border.xyz * slopes)) * turn;
    return border.w / net.x;
}
float groove(float d, float width) {
    return 1. - smoothstep(0., width, abs(d));
}
float unfaded(float pixel, vec4 net) {
    return 1. - smoothstep(fading.x, fading.y, pixel * net.x);
}
// How much of a network shows and over how much of it a pixel reaches, across a border it lies `away` from.
vec2 pixelAcross(vec3 away, float narrow, float most, vec4 net) {
    float there = abs(dot(away, dFdx(materialAt))) + abs(dot(away, dFdy(materialAt)));
    return vec2(unfaded(narrow, net) * unfaded(there, net), clamp(there, zones.w, most));
}
// The height over the large cells by the distance to their border, with their cracks `crack` deep.
float cellHeight(float d, float crack) {
    return cellRelief.y * (groove(d, cellRelief.x) - 1.) - crack * groove(d, cellRelief.z);
}
// The gradient of the skin's height, along the surface with the normal `outward`, the mean over the texel: what
// a texel is too coarse for grows faint and goes, and is not worked out.
vec3 skinSlope(vec3 outward) {
    uint seed = seeds.x * 8u;
    vec3 at = turn * materialAt, slope = vec3(0), away;
    float across = length(dFdx(materialAt)), down = length(dFdy(materialAt));
    float narrow = min(across, down), wide = max(across + down, zones.w);
    if (unfaded(narrow, cellNet) <= 0.) {
        return vec3(0);
    }
    float zone = 0.;
    vec3 zoneSlope = vec3(0);
    if (cellRelief.w > 0.) {
        mat3 slopes;
        float field = .5 + .5 * valueNoise(at * zones.x, seed + seeds.w, slopes).x;
        float s = clamp((field - zones.y + zones.z) / (2. * zones.z), 0., 1.);
        zone = s * s * (3. - 2. * s);
        zoneSlope = 6. * s * (1. - s) / (2. * zones.z) * .5 * zones.x *
                    (vec3(slopes[0].x, slopes[1].x, slopes[2].x) * turn);
    }
    if (cellRelief.y > 0. || cellRelief.w > 0.) {
        float within = min(cellRelief.x + .5 * wide, cellNet.w);
        float d = networkAt(at, cellNet, within, seed + seeds.y, away);
        vec2 pixel = pixelAcross(away, narrow, 2. * (within - cellRelief.x), cellNet);
        float crack = mix(crackle.z, 1., zone) * cellRelief.w;
        slope += pixel.x * (cellHeight(d + .5 * pixel.y, crack) - cellHeight(d - .5 * pixel.y, crack)) /
                 pixel.y * away;
        slope -= pixel.x * (1. - crackle.z) * cellRelief.w * groove(d, cellRelief.z) * zoneSlope;
    }
    if (zone > 0. && unfaded(narrow, crackleNet) > 0.) {
        float within = min(crackle.x + .5 * wide, crackleNet.w);
        float d = networkAt(at, crackleNet, within, seed + seeds.z, away);
        vec2 pixel = pixelAcross(away, narrow, 2. * (within - crackle.x), crackleNet);
        slope -= pixel.x * crackle.y * zone *
                 (groove(d + .5 * pixel.y, crackle.x) - groove(d - .5 * pixel.y, crackle.x)) / pixel.y * away;
        slope -= pixel.x * crackle.y * groove(d, crackle.x) * zoneSlope;
    }
    slope -= dot(slope, outward) * outward;
    return slope * min(1., crackle.w / max(length(slope), 1e-6));
}
void main() {
    if (settledThere.z > .5) { // alike over a triangle
        texel = vec4(vec3(128. / 255.), 1);
        return;
    }
    vec3 n = normalize(facing.xyz);
    vec3 slope = skinSlope(vec3(n.xy, -n.z)); // in the material's frame, where z runs back
    texel = vec4((slope / crackle.w * 127. + 128.) / 255., 1);
}
#endif
