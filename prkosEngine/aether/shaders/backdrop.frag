#version 450
// What stands behind everything (prkos/aether/backdrop.hpp): the sky and up to 12 layers in one pass over the
// whole view. The layers are gone through from the nearest to the farthest, and what is covered already is not
// read, so mountains cost no more than the sky they hide. renderBackdrop in backdrop.cpp is the same on the CPU.
//
// Run by SDL's 2D renderer (SDL_GPURenderState): its texture is binding 0 and white, its uv the view's.
layout(location = 0) in vec4 tint;
layout(location = 1) in vec2 uv;
layout(location = 0) out vec4 pixel;
layout(set = 2, binding = 0) uniform sampler2D white;
layout(set = 2, binding = 1) uniform sampler2D picture0;
layout(set = 2, binding = 2) uniform sampler2D picture1;
layout(set = 2, binding = 3) uniform sampler2D picture2;
layout(set = 2, binding = 4) uniform sampler2D picture3;
layout(set = 2, binding = 5) uniform sampler2D picture4;
layout(set = 2, binding = 6) uniform sampler2D picture5;
layout(set = 2, binding = 7) uniform sampler2D picture6;
layout(set = 2, binding = 8) uniform sampler2D picture7;
layout(set = 2, binding = 9) uniform sampler2D picture8;
layout(set = 2, binding = 10) uniform sampler2D picture9;
layout(set = 2, binding = 11) uniform sampler2D picture10;
layout(set = 2, binding = 12) uniform sampler2D picture11;
struct Layer {
    vec4 map;   // picture coordinate = (view heights from the middle, share of the height) * xy + zw
    vec4 shade; // colour in the shade or tint; opacity
    vec4 lit;   // colour in the light; 0: light from the left, 1: from the right
    vec4 air;   // colour of the air; mist at the foot
    vec4 rest;  // 0 shines, 1 is lit, 2 sun; mip level; twinkling; snow
};
layout(set = 3, binding = 0, std140) uniform Pass {
    vec4 view;   // layers, seconds, aspect, height in pixels
    vec4 sky[4]; // colours from the top down; the height each stands at
    vec4 sun;    // its middle, radius, glow
    vec4 sunColour; // disc colour, 1 for the moon
    Layer layers[12];
};

vec3 sum = vec3(0), through = vec3(1);

void shine(vec3 light) {
    light = clamp(light, 0.0, 1.0);
    sum += through * light;
    through *= 1.0 - light;
}
void show(Layer layer, vec4 t, float v) {
    if (layer.rest.x == 1.0) {
        const vec3 snow = 0.5 * (layer.lit.rgb + max(layer.lit.r, max(layer.lit.g, layer.lit.b)));
        const float light = mix(t.r, t.g, layer.lit.a), cover = t.a * layer.shade.a;
        vec3 c = mix(layer.shade.rgb, layer.lit.rgb, light);
        c = mix(c, mix(layer.shade.rgb, snow, 0.25 + 0.75 * light), t.b * layer.rest.w);
        c = mix(c, layer.air.rgb, layer.air.a * smoothstep(0.1, 1.0, v));
        sum += through * c * cover;
        through *= 1.0 - cover;
    } else {
        const float flicker = 1.0 + layer.rest.z * sin(view.y * (1.5 + 3.0 * t.a) + 40.0 * t.a);
        shine(t.rgb * layer.shade.rgb * layer.shade.a * flicker);
    }
}
// Disc coordinates, as in backdrop.cpp.
float moonLight(vec2 q) {
    float z = sqrt(max(0.0, 1.0 - dot(q, q)));
    float relief = sin(7.0 * q.x + 2.0 * q.y) + cos(9.0 * q.y - 3.0 * q.x) +
                   0.45 * sin(19.0 * q.x + 16.0 * q.y) + 0.25 * cos(31.0 * q.y - 24.0 * q.x);
    float plains = smoothstep(0.15, 0.85, relief - 0.8 * q.y);
    return (0.57 + 0.43 * z) * (1.0 - 0.24 * plains);
}
void showSun(vec2 p, float opacity) {
    const float far = distance(p, sun.xy), radius = sun.z;
    const float disc = 1.0 - smoothstep(radius * 0.96, radius * 1.04, far);
    const float glow = sun.w * (0.55 * exp(-far / (radius * 1.6)) + 0.30 * exp(-far / (radius * 7.0)));
    // The disc hides the sky, or a low red sun would turn as pale as what is behind it.
    vec3 face = mix(sunColour.rgb, vec3(1), 0.3);
    if (sunColour.a > 0.0 && disc > 0.0) {
        face = mix(sunColour.rgb, vec3(1), 0.55) * moonLight((p - sun.xy) / radius);
    }
    sum += through * face * disc * opacity;
    through *= 1.0 - disc * opacity;
    shine(opacity * sunColour.rgb * glow);
}

void main() {
    const vec2 p = vec2((uv.x - 0.5) * view.z, uv.y);
#define LAYER(i, picture)                                                                                             \
    if (i < int(view.x) && layers[i].shade.a > 0.0 && max(through.r, max(through.g, through.b)) > 0.004) {   \
        if (layers[i].rest.x == 2.0) {                                                                       \
            showSun(p, layers[i].shade.a);                                                                   \
        } else {                                                                                             \
            const vec2 q = p * layers[i].map.xy + layers[i].map.zw;                                          \
            show(layers[i], textureLod(picture, q, layers[i].rest.y), q.y);                              \
        }                                                                                                    \
    }
    LAYER(11, picture11)
    LAYER(10, picture10)
    LAYER(9, picture9)
    LAYER(8, picture8)
    LAYER(7, picture7)
    LAYER(6, picture6)
    LAYER(5, picture5)
    LAYER(4, picture4)
    LAYER(3, picture3)
    LAYER(2, picture2)
    LAYER(1, picture1)
    LAYER(0, picture0)
    vec3 back = sky[0].rgb;
    for (int k = 1; k < 4; ++k) {
        back = mix(back, sky[k].rgb, smoothstep(sky[k - 1].a, sky[k].a, uv.y));
    }
    // Less than a step of an 8-bit colour of grain: dark skies show no bands.
    const float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;
    pixel = vec4(sum + through * back + grain / 255.0, 1) * tint * texture(white, vec2(0.5));
}
