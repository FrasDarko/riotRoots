#version 450
// The lit fog of one output pixel (the CPU form: fogFilm and upsampleLight in composite.cpp,
// lightAtMouths in beamMouth.cpp):
//     Tview = exp(-sigmaView max(rho, 0) D)
//     Afilm = (1 - Tview)(1 - Mfront)
//     Cfilm = Afilm (ambient + scatterColour scatterGain L)
// L is the transfer's light, upsampled from its coarser grid with weights by distance and by how alike the
// coarse cells' coverage is to the fine coverage here, so light does not leak across a wall the coarse grid
// resolves. In uniform fog, a few disc lights and opaque rectangles can be evaluated directly
// at the output pixel, so the shape of the shadow is independent of the transfer grid.
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 film;
layout(set = 2, binding = 0) uniform sampler2D density;   // R: the medium (density lattice)
layout(set = 2, binding = 1) uniform sampler2D instant;   // R: the splats' instant density (transfer grid)
layout(set = 2, binding = 2) uniform sampler2D light;     // RGB: received light (transfer grid)
layout(set = 2, binding = 3) uniform sampler2D coverage;  // R: coverage as the transfer saw it
layout(set = 2, binding = 4) uniform sampler2D lightMask; // R: the caller's light mask (borrowed)
layout(set = 2, binding = 5) uniform sampler2D frontMask; // R: what stands in front of the medium (borrowed)
layout(set = 2, binding = 6) uniform sampler2D skyMask;
layout(set = 2, binding = 7) uniform sampler2D sunMask;
struct Disc {
    vec4 place; // world centre and radius
    vec4 power; // RGB intensity divided by 2 pi
};
struct Mouth { // prkos::aether::BeamMouth
    vec4 place; // where the lamp stands; the distances over which the grid's light takes over
    vec4 aim;   // where it shines; half its opening and how soft its edge is at the lamp, radians
    vec4 power; // what it sends a metre away; closer than w it grows no stronger
    vec4 behind; // the nearest place its own light does not reach; extinction per metre; how soft its edge is at place.w
};
struct Box {
    vec4 bounds; // world centre, local half extents
    vec4 axis;   // local positive x in world space
};
layout(set = 3, binding = 0, std140) uniform Look {
    vec4 visible;      // the output's rectangle of the plane: left, top, width, height
    vec4 densityArea;  // left, top, width, height
    vec4 transferArea; // left, top, width, height
    vec4 lightMaskArea;
    vec4 frontMaskArea;
    vec4 skyArea;
    vec4 sunArea;
    vec4 sunlight;
    vec4 view;         // sigmaView, depth D, scatter gain, sharpness of the edge weights
    vec4 ambient;      // rgb, output pixel width in metres
    vec4 scatter;      // rgb: scatter colour, extinction per metre
    vec4 atmosphere;   // base, gradient per metre, reference y; 1 when the transfer ran
    ivec4 grids;       // transfer width, height, per-pixel disc and box counts
    Disc discs[4];
    Box boxes[8];
    ivec4 counts; // mouths
    Mouth mouths[16];
};

// A ray segment and an oriented box separate on either box axis or the ray normal.
// Test the finite segment so a wall behind the receiver cannot shadow the receiver.
float visibility(vec2 origin, vec2 p, vec2 direction, float distanceM, float radius) {
    float visibleShare = 1.0;
    for (int i = 0; i < grids.w; ++i) {
        const vec4 box = boxes[i].bounds;
        const vec2 x = boxes[i].axis.xy;
        const mat2 local = mat2(x.x, -x.y, x.y, x.x);
        const vec2 a = local * (origin - box.xy);
        const vec2 b = local * (p - box.xy);
        if (any(greaterThan(max(min(a, b), -max(a, b)), box.zw))) {
            continue;
        }
        const vec2 ray = local * direction;
        const vec2 n = vec2(-ray.y, ray.x);
        const float side = dot(a, n);
        const float gap = abs(side) - dot(abs(n), box.zw);

        // Project the source radius and the pixel footprint onto the silhouette corner.
        // The penumbra grows away from the contact and never snaps to a transfer texel.
        const vec2 corner = sign(side) * sign(n) * box.zw;
        const float t = clamp(dot(corner - a, ray) / distanceM, 0.0, 1.0);
        const float width = max(0.65 * ambient.w * t, radius * (1.0 - t));
        visibleShare *= smoothstep(-max(width, 1e-6), max(width, 1e-6), gap);
    }
    return visibleShare;
}

vec3 directLight(vec2 p) {
    vec3 sum = vec3(0);
    for (int k = 0; k < grids.z; ++k) {
        const vec2 origin = discs[k].place.xy;
        const float radius = discs[k].place.z;
        const vec2 delta = p - origin;
        const float d = max(length(delta), 1e-6);
        const float v = visibility(origin, p, delta / d, d, radius);
        const float falloff = exp(-scatter.w * d) / max(d, max(radius, ambient.w * 0.5));
        sum += discs[k].power.rgb * (v * falloff);
    }
    return sum;
}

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

vec3 received(vec2 p) {
    return upsampledLight(p, clamp(sampleOr0(lightMask, lightMaskArea, p), 0.0, 1.0));
}

// The light at p, close to lamps that shine one way from the lamps themselves (lightAtMouths in beamMouth.cpp):
// the grid is too coarse for the inside of their housings.
vec3 lightAtMouths(vec2 p, vec3 light) {
    for (int k = 0; k < counts.x; ++k) {
        const Mouth m = mouths[k];
        const vec2 off = p - m.place.xy;
        const float d = length(off);
        if (d >= m.place.w) {
            continue;
        }
        const float angle = atan(abs(m.aim.x * off.y - m.aim.y * off.x), dot(m.aim.xy, off));
        const float soft = mix(m.aim.w, m.behind.w, d / m.place.w);
        const float beam = 1.0 - smoothstep(m.aim.z - soft, m.aim.z + soft, angle);
        const vec3 own = m.power.rgb * (beam * exp(-m.behind.z * d) / max(d, m.power.w));
        light = mix(own + received(m.behind.xy), light, smoothstep(m.place.z, m.place.w, d));
    }
    return light;
}

void main() {
    const vec2 p = visible.xy + uv * visible.zw;
    float rho = max(atmosphere.x + atmosphere.y * (p.y - atmosphere.z), 0.0);
    rho += max(sampleOr0(density, densityArea, p), 0.0) + max(sampleOr0(instant, transferArea, p), 0.0);
    const float front = clamp(sampleOr0(frontMask, frontMaskArea, p), 0.0, 1.0);
    vec3 l = vec3(0);
    if (grids.z > 0) {
        l = directLight(p);
    } else if (atmosphere.w > 0.5) {
        l = lightAtMouths(p, received(p));
    }
    const float tView = exp(-view.x * rho * view.y);
    const float a = (1.0 - tView) * (1.0 - front);
    float sky = skyArea.z > 0.0 ? sampleOr0(skyMask, skyArea, p) : 1.0;
    l += sunlight.rgb * sampleOr0(sunMask, sunArea, p);
    film = vec4((ambient.rgb * sky + scatter.rgb * view.z * max(l, vec3(0))) * a, a);
}
