#version 450
// One sprite's pixels: the atlas (premultiplied linear; two frames blended with the same weight for every
// channel) or a soft dot (1 - r^2)^2, times the sprite's colour; elements behind or inside the medium are
// cut where something stands in front of it. Target 0 gets the colour, target 1 the share that should
// bloom; both blend ONE, ONE_MINUS_SRC_ALPHA (premultiplied over), so the bloom is covered like the colour.
layout(location = 0) in vec2 uvA;
layout(location = 1) in vec2 uvB;
layout(location = 2) in vec2 local;
layout(location = 3) flat in vec4 colour;
layout(location = 4) flat in vec4 flags;
layout(location = 5) in vec2 targetUv;
layout(location = 0) out vec4 pixel;
layout(location = 1) out vec4 bloom;
layout(set = 2, binding = 0) uniform sampler2D atlas;     // premultiplied linear (decoded at load)
layout(set = 2, binding = 1) uniform sampler2D frontMask; // R: what stands in front of the medium
layout(set = 3, binding = 0, std140) uniform Front {
    vec4 frontMap; // the target's uv to the front mask's uv: scale x, y, offset x, y
};

void main() {
    vec4 t;
    if (flags.x > 0.5) {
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
    bloom = vec4(c.rgb * flags.y, c.a);
}
