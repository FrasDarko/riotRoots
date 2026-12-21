#version 450
// The lit fog of one output pixel (fogFilm and upsampleLight in composite.cpp are the CPU form):
//     Tview = exp(-sigmaView max(rho, 0) D)
//     Afilm = (1 - Tview)(1 - Mfront)
//     Cfilm = Afilm (ambient + scatterColour scatterGain L)
// L is the transfer's light, upsampled from its coarser grid with weights by distance and by how alike the
// coarse cells' coverage is to the fine coverage here, so light does not leak across a wall the coarse grid
// resolves. Without the transfer (mode 0) L is 0: ambient fog only.
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 film;
layout(set = 2, binding = 0) uniform sampler2D density;   // R: the medium (density lattice)
layout(set = 2, binding = 1) uniform sampler2D instant;   // R: the splats' instant density (transfer grid)
layout(set = 2, binding = 2) uniform sampler2D light;     // RGB: received light (transfer grid)
layout(set = 2, binding = 3) uniform sampler2D coverage;  // R: coverage as the transfer saw it
layout(set = 2, binding = 4) uniform sampler2D lightMask; // R: the caller's light mask (borrowed)
layout(set = 2, binding = 5) uniform sampler2D frontMask; // R: what stands in front of the medium (borrowed)
layout(set = 3, binding = 0, std140) uniform Look {
    vec4 visible;      // the output's rectangle of the plane: left, top, width, height
    vec4 densityArea;  // left, top, width, height
    vec4 transferArea; // left, top, width, height
    vec4 lightMaskArea;
    vec4 frontMaskArea;
    vec4 view;         // sigmaView, depth D, scatter gain, sharpness of the edge weights
    vec4 ambient;      // rgb
    vec4 scatter;      // rgb: scatter colour
    vec4 atmosphere;   // base, gradient per metre, reference y; 1 when the transfer ran
    ivec4 grids;       // transfer width, height
};

float sampleOr0(sampler2D image, vec4 area, vec2 p) {
    if (area.z <= 0.0) {
        return 0.0;
    }
    const vec2 q = (p - area.xy) / area.zw;
    if (any(lessThan(q, vec2(0))) || any(greaterThan(q, vec2(1)))) {
        return 0.0;
    }
    return textureLod(image, q, 0.0).r;
}

vec3 upsampledLight(vec2 p, float here) {
    const ivec2 size = grids.xy;
    const vec2 c = (p - transferArea.xy) / transferArea.zw * vec2(size) - 0.5;
    const ivec2 c0 = ivec2(floor(c));
    const vec2 t = c - vec2(c0);
    vec3 sum = vec3(0);
    float total = 0.0, bestDifference = 2.0;
    vec3 best = vec3(0);
    for (int dy = 0; dy < 2; dy++) {
        for (int dx = 0; dx < 2; dx++) {
            const ivec2 at = clamp(c0 + ivec2(dx, dy), ivec2(0), size - 1);
            const float w = (dx == 1 ? t.x : 1.0 - t.x) * (dy == 1 ? t.y : 1.0 - t.y);
            const float difference = abs(texelFetch(coverage, at, 0).r - here);
            const float like = exp(-view.w * difference);
            const vec3 l = texelFetch(light, at, 0).rgb;
            sum += l * w * like;
            total += w * like;
            if (difference < bestDifference) {
                bestDifference = difference;
                best = l;
            }
        }
    }
    return total > 1e-4 ? sum / total : best;
}

void main() {
    const vec2 p = visible.xy + uv * visible.zw;
    float rho = max(atmosphere.x + atmosphere.y * (p.y - atmosphere.z), 0.0);
    rho += max(sampleOr0(density, densityArea, p), 0.0) + max(sampleOr0(instant, transferArea, p), 0.0);
    const float front = clamp(sampleOr0(frontMask, frontMaskArea, p), 0.0, 1.0);
    vec3 l = vec3(0);
    if (atmosphere.w > 0.5) {
        l = upsampledLight(p, clamp(sampleOr0(lightMask, lightMaskArea, p), 0.0, 1.0));
    }
    const float tView = exp(-view.x * rho * view.y);
    const float a = (1.0 - tView) * (1.0 - front);
    film = vec4((ambient.rgb + scatter.rgb * view.z * max(l, vec3(0))) * a, a);
}
