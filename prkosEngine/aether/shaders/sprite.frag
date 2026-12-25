#version 450
#extension GL_GOOGLE_include_directive : require
// One sprite's pixels: the atlas (premultiplied linear; two frames blended with the same weight for every
// channel) or a soft dot (1 - r^2)^2, times the sprite's colour; a ribbon's segment: its colour times the
// edge clamp((w/2 - distance) / soft + 1/2, 0, 1), or its softer fall, and the fade along it (drawRibbon in
// reference.cpp; two segments are cut along the line that halves the angle between them, so neither a straight
// line nor a bend is covered twice where they meet). Elements
// behind or inside the medium are cut where something stands in front of it. Target 0 gets the colour,
// target 1 the share that should bloom; both blend ONE, ONE_MINUS_SRC_ALPHA (premultiplied over), so the
// bloom is covered like the colour.
layout(location = 0) in vec2 uvA;
layout(location = 1) in vec2 uvB;
layout(location = 2) in vec2 local;
layout(location = 3) flat in vec4 colour;
layout(location = 4) flat in vec4 flags;
layout(location = 5) in vec2 targetUv;
layout(location = 6) flat in int index;
layout(location = 7) flat in int boundary;
layout(location = 8) in vec2 planePoint;
layout(location = 0) out vec4 pixel;
#ifndef OVERLAY
layout(location = 1) out vec4 bloom;
#endif
layout(set = 2, binding = 0) uniform sampler2D atlas;     // premultiplied linear (decoded at load)
layout(set = 2, binding = 1) uniform sampler2D frontMask; // R: what stands in front of the medium
layout(set = 2, binding = 2, std430) readonly buffer Sprites {
    vec4 rows[]; // six per sprite, followed by any burst boundaries
};
layout(set = 3, binding = 0, std140) uniform Front {
    vec4 frontMap; // the target's uv to the front mask's uv: scale x, y, offset x, y
};

#include "boundary.glsl"

void main() {
    if (beyondBoundary(boundary, planePoint)) discard;
    vec4 t;
    if (flags.x > 1.5) {
        const vec4 placement = rows[6 * index];
        const vec4 turn = rows[6 * index + 1];
        const vec4 ends = rows[6 * index + 3];
        const vec2 a = placement.xy, b = placement.zw;
        const vec2 ab = b - a;
        const float len2 = dot(ab, ab);
        const float raw = len2 > 0.0 ? dot(uvA - a, ab) / len2 : 0.0;
        const vec4 partings = rows[6 * index + 4];
        // Where another segment goes on, what lies beyond the line between them belongs to it.
        if ((ends.x < 0.5 && dot(uvA - a, partings.xy) < 0.0) ||
            (ends.y < 0.5 && dot(uvA - b, partings.zw) >= 0.0)) {
            discard;
        }
        const float k = clamp(raw, 0.0, 1.0);
        const float d = length(uvA - (a + k * ab));
        const float edge = ends.z > 0.0 ? smoothstep(0.0, 1.0, (turn.x - d) / max(turn.y, ends.z * turn.x))
                                        : clamp((turn.x - d) / turn.y + 0.5, 0.0, 1.0);
        t = vec4(edge * mix(turn.z, turn.w, k));
    } else if (flags.x > 0.5) {
        t = mix(texture(atlas, uvA), texture(atlas, uvB), flags.w);
    } else {
        const vec2 q = local * 2.0 - 1.0;
        const float r2 = dot(q, q);
        const float d = r2 < 1.0 ? (1.0 - r2) * (1.0 - r2) : 0.0;
        t = vec4(d);
    }
    vec4 c = colour * t;
    if (flags.z > 0.5) {
        c *= 1.0 - clamp(texture(frontMask, targetUv * frontMap.xy + frontMap.zw).r, 0.0, 1.0);
    }
    if (c.a <= 0.0 && max(c.r, max(c.g, c.b)) <= 0.0) {
        discard;
    }
    pixel = c;
#ifndef OVERLAY
    bloom = vec4(c.rgb * flags.y, c.a);
#endif
}
