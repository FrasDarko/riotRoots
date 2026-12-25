#version 450
#extension GL_GOOGLE_include_directive : require
// A light as it is seen (prkos::paint::LampSet): a point lamp's lens with a halo round it, or a strip's
// diffuser in its dark rail. What stands nearer than it covers it, as the shadow lattice has it. Its
// colour is premultiplied: what glows adds to the picture, what is solid (alpha) takes the place of it.
layout(location = 0) in vec2 fromMiddle;
layout(location = 1) in vec2 positionM;
layout(location = 2) flat in vec4 shape;
layout(location = 3) flat in vec4 light;
layout(location = 0) out vec4 pixel;
layout(set = 2, binding = 0) uniform sampler2D depth;
layout(set = 3, binding = 0, std140) uniform Seen {
    vec4 lattice;     // The shadow lattice's corner in level metres, its texels per metre, 1 when it is cast.
    vec4 latticeSize; // Its texels in use.
    vec4 metric;      // Pixels per metre; 1 with halos.
};
#include "latticeDepth.glsl"

// The share of the pixel that nothing nearer covers.
float uncovered() {
    if (lattice.w == 0.) {
        return 1.;
    }
    vec2 f = clamp((positionM - lattice.xy) * lattice.z - .5, vec2(0), latticeSize.xy - 1.001);
    ivec2 p = ivec2(f);
    vec2 t = f - vec2(p);
    vec4 open;
    const ivec2 corner[4] = ivec2[](ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 1));
    for (int k = 0; k < 4; k++) {
        open[k] = step(shape.z, depthOf(texelFetch(depth, p + corner[k], 0).r));
    }
    return mix(mix(open.x, open.y, t.x), mix(open.z, open.w, t.x), t.y);
}
// The share of the pixel within a box round the middle.
float within(vec2 halfSize) {
    vec2 d = abs(fromMiddle) - halfSize;
    vec2 inside = clamp(.5 - d * metric.x, 0., 1.);
    return inside.x * inside.y;
}

void main() {
    float ppm = metric.x;
    vec3 colour = light.rgb;
    if (shape.x > 0.) {
        float h = max(.45 / ppm, .022), bright = min(1., 2. * light.w) * min(1., .36 * shape.x * ppm);
        float rail = .95 * within(vec2(shape.x + 2. * h, 2.3 * h)) * smoothstep(8., 16., ppm);
        vec2 beyond = max((abs(fromMiddle) - vec2(shape.x, h)) * vec2(2., 1.), 0.);
        float glow = 1. - min(length(beyond) / .225, 1.);
        pixel = vec4(vec3(.09, .1, .12) * rail, rail);
        pixel.rgb += bright * (.37 * glow * glow * smoothstep(4., 8., ppm) * colour +
                               within(vec2(shape.x, h)) * (.5 + .5 * colour));
    } else {
        float r = length(fromMiddle), lens = max(1.5 / ppm, shape.y);
        float solid = mix(1., .8, min(r / lens, 1.)) * clamp(.5 + (lens - r) * ppm, 0., 1.);
        pixel = vec4(.35 * metric.y * max(1. - r / .45, 0.) * colour, 0.);
        pixel = mix(pixel, vec4(mix(vec3(1., 1., .95), colour, min(r / lens, 1.)), 1.), solid);
    }
    pixel *= uncovered();
}
