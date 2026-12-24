#version 450
// Aether's output is built back to front on one HDR target (and its bloom share on a second), blended
// ONE, ONE_MINUS_SRC_ALPHA: Behind elements, the back half of the film, Inside elements, the front half,
// Front elements (composeLayers in composite.cpp is the CPU form). Sharp elements at the output's size are
// drawn straight onto it by sprite.frag; this shader adds the rest, one full-screen draw each:
//   mode 0: a group of soft (or reduced sharp) elements, upsampled from its own target;
//   mode 1: the back half, mode 2: the front half, mode 3: full film with no Inside elements.
// The halves h satisfy h + (1 - h.a) h = film exactly: alpha 1 - sqrt(1 - A), colour C / (2 - alpha).
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 pixel;
layout(set = 2, binding = 0) uniform sampler2D group;      // mode 0: the group's colour
#ifdef OVERLAY
layout(set = 2, binding = 1) uniform sampler2D film;
#else
layout(location = 1) out vec4 bloom;
layout(set = 2, binding = 1) uniform sampler2D groupBloom; // mode 0: its bloom share
layout(set = 2, binding = 2) uniform sampler2D film;       // modes 1, 2 and 3 (fogFilm.frag)
#endif
layout(set = 3, binding = 0, std140) uniform Layer {
    ivec4 mode;  // mode
    vec4 look;   // the fog's bloom scale
    vec4 groupMap; // the output's uv to the group target's uv: scale x, y, offset x, y
};

void main() {
    if (mode.x == 0) {
        const vec2 q = uv * groupMap.xy + groupMap.zw;
        pixel = texture(group, q);
#ifndef OVERLAY
        bloom = texture(groupBloom, q);
#endif
        return;
    }
    const vec4 f = texture(film, uv);
    if (mode.x == 3) {
        pixel = f;
#ifndef OVERLAY
        bloom = vec4(f.rgb * look.x, f.a);
#endif
        return;
    }
    const float a = clamp(f.a, 0.0, 1.0);
    const float half_ = 1.0 - sqrt(1.0 - a);
    const vec4 h = vec4(f.rgb / (2.0 - half_), half_);
    pixel = h;
#ifndef OVERLAY
    bloom = vec4(h.rgb * look.x, h.a);
#endif
}
