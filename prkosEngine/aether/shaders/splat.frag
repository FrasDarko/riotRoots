#version 450
// One splat's cells (splat.vert), as rasteriseTransfer does on the CPU:
//   light:     the power spread over points of the shape at most half a cell apart (a sunflower over a
//              disc, a lattice over a box, a row along a segment), each point's share given to the four
//              nearest cell centres by bilinear weights, so nothing flickers as a source moves between cells;
//   density:   instant density with the falloff (1 - x^2)^2 over the falloff radius;
//   occlusion: the same falloff, or 1 inside an opaque source.
// Blending, set by the runner:
//   target 0 emission:        ONE, ONE (adds light)
//   target 1 instant density: ONE, ONE
//   target 2 occlusion:       ONE, ONE_MINUS_SRC_COLOR, so coverages combine as 1 - (1 - a)(1 - b)
struct Splat {
    vec4 place;
    vec4 shape;
    vec4 emission;
    vec4 cover;
};
layout(set = 2, binding = 0, std430) readonly buffer Splats {
    Splat splats[];
};
layout(set = 3, binding = 0, std140) uniform Grid {
    vec4 area; // the transfer grid: left, top, width, height (metres)
    vec4 cell; // cell metres
};
layout(location = 0) flat in int index;
layout(location = 0) out vec4 light;
layout(location = 1) out vec4 density;
layout(location = 2) out vec4 occlusion;

float tent(vec2 d) {
    const vec2 w = max(vec2(0), vec2(1) - abs(d) / cell.x);
    return w.x * w.y;
}

float segmentDistance(vec2 p, vec2 a, vec2 b) {
    const vec2 ab = b - a;
    const float len2 = dot(ab, ab);
    const float t = len2 > 0.0 ? clamp(dot(p - a, ab) / len2, 0.0, 1.0) : 0.0;
    return length(p - (a + t * ab));
}

void main() {
    const Splat s = splats[index];
    const vec2 p = area.xy + gl_FragCoord.xy * cell.x; // this cell's centre
    const int kind = int(s.place.w + 0.5);
    const int n = int(s.shape.z + 0.5);

    float weight = 0.0;
    if (n > 0 && max(s.emission.r, max(s.emission.g, s.emission.b)) > 0.0) {
        if (kind == 1) {
            const int nx = int(s.cover.z + 0.5), ny = int(s.cover.w + 0.5);
            const vec2 step = 2.0 * s.shape.xy / vec2(nx, ny);
            for (int j = 0; j < ny; j++) {
                for (int i = 0; i < nx; i++) {
                    weight += tent(p - (s.place.xy - s.shape.xy + (vec2(i, j) + 0.5) * step));
                }
            }
        } else if (kind == 2) {
            for (int k = 0; k < n; k++) {
                const float t = n == 1 ? 0.5 : float(k) / float(n - 1);
                weight += tent(p - mix(s.place.xy, s.shape.xy, t));
            }
        } else {
            const float golden = 3.14159265 * (3.0 - sqrt(5.0));
            for (int k = 0; k < n; k++) {
                const float r = s.place.z * sqrt((float(k) + 0.5) / float(n));
                const float a = float(k) * golden;
                weight += tent(p - (s.place.xy + r * vec2(cos(a), sin(a))));
            }
        }
        weight /= float(n);
    }
    light = vec4(s.emission.rgb * weight, 0.0);

    float f = 0.0;
    if (s.cover.y > 0.0) {
        const float x = length(p - s.place.xy) / s.cover.y;
        f = x < 1.0 ? (1.0 - x * x) * (1.0 - x * x) : 0.0;
    }
    density = vec4(max(s.emission.a, 0.0) * f);
    float o = clamp(s.cover.x, 0.0, 1.0) * f;
    if (s.shape.w > 0.5) {
        bool inside;
        if (kind == 1) {
            inside = all(lessThanEqual(abs(p - s.place.xy), s.shape.xy));
        } else if (kind == 2) {
            inside = segmentDistance(p, s.place.xy, s.shape.xy) <= s.place.z;
        } else {
            inside = length(p - s.place.xy) <= s.place.z;
        }
        o = inside ? 1.0 : o;
    }
    occlusion = vec4(o);
}
