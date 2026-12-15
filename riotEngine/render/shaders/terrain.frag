#version 450
#extension GL_GOOGLE_include_directive : require
// A painted terrain tile, as painted under the level's sun, with the lamp's light added from its surface.
layout(location = 0) in vec2 uv;
layout(location = 1) in vec2 positionM;
layout(location = 0) out vec4 pixel;
// The picture and the albedo are sRGB textures: sampled in linear light.
layout(set = 2, binding = 0) uniform sampler2D picture;
layout(set = 2, binding = 1) uniform sampler2D albedoMap; // Albedo at shading value 1, occlusion in alpha.
layout(set = 2, binding = 2) uniform sampler2D normalMap; // Normal x and y, depth.
layout(set = 3, binding = 0, std140) uniform Light {
    vec4 lamp;       // In level metres: position, height over the surface, reach (0 = off).
    vec4 lampColour; // Linear colour times strength.
};
#include "lamp.glsl"
vec3 displayColor(vec3 c) {
    return mix(12.92 * c, 1.055 * pow(max(c, vec3(0)), vec3(1. / 2.4)) - .055, greaterThan(c, vec3(.0031308)));
}
void main() {
    pixel = texture(picture, uv);
    vec3 lit = pixel.rgb;
    if (lamp.w > 0.) {
        vec4 albedo = texture(albedoMap, uv);
        vec2 slope = texture(normalMap, uv).xy * 2. - 1.;
        vec3 n = vec3(slope, sqrt(max(1. - dot(slope, slope), 0.)));
        vec3 towards;
        vec3 received = lampLight(lamp, lampColour, positionM, towards);
        // Hollows the sky hardly reaches hide from the lamp as well.
        lit += lampDiffuse(albedo.rgb, n, received, towards) * (.35 + .65 * albedo.a);
    }
    pixel.rgb = displayColor(lit);
}
