#version 450
// One splat's cells (splat.vert). Blending, set by the runner:
//   target 0 emission:        ONE, ONE (adds light)
//   target 1 instant density: ONE, ONE
//   target 2 occlusion:       ONE, ONE_MINUS_SRC_COLOR, so coverages combine as 1 - (1 - a)(1 - b)
layout(location = 0) in vec2 local;
layout(location = 1) flat in vec4 emission;
layout(location = 2) flat in vec4 extra;
layout(location = 0) out vec4 light;
layout(location = 1) out vec4 density;
layout(location = 2) out vec4 occlusion;

void main() {
    const float r2 = dot(local, local);
    if (r2 > 1.0) {
        discard;
    }
    const float k = (1.0 - r2) * (1.0 - r2); // the CPU's falloff
    light = emission;                        // even over the disc, as the CPU's points
    density = vec4(extra.x * k);
    occlusion = vec4(extra.z > 0.5 ? 1.0 : clamp(extra.y, 0.0, 1.0) * k);
}
