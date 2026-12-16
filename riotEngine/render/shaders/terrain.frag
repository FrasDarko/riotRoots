#version 450
#extension GL_GOOGLE_include_directive : require
// A painted terrain tile. One painted as its surface (riot::terrain::paint::Surface) is lit here: the shading
// of paintTile() under the level's sun, the same picture to within the rounding of the surface (the terrain
// tests light it again the same way) and the shadows the rock casts on the GPU, with the lamp's light added
// to the shading value. One painted as a picture shows it.
layout(location = 0) in vec2 uv;
layout(location = 1) in vec2 positionM;
layout(location = 2) flat in float surface; // 1: the tile is its surface; 0: its picture
layout(location = 0) out vec4 pixel;
layout(set = 2, binding = 0) uniform sampler2D picture;  // sRGB: sampled in linear light.
layout(set = 2, binding = 1) uniform sampler2D geometry; // Octahedral normal u and v, depth, value factor / 4.
layout(set = 2, binding = 2) uniform sampler2D lighting; // Occlusion, shadow, hole sky, coverage.
layout(set = 2, binding = 3) uniform sampler2D terms;    // Warmth, stain, saturation, tone.
// The rock's shadow lattice (PainterlyRenderer): its softened cast shadow and its depth (far where empty).
layout(set = 2, binding = 4) uniform sampler2D castShadow;
layout(set = 2, binding = 5) uniform sampler2D latticeDepth;
layout(set = 3, binding = 0, std140) uniform Light {
    vec4 lamp;       // In level metres: position, height over the surface, reach (0 = off).
    vec4 lampColour; // Linear colour times strength.
    vec4 lattice;    // The shadow lattice: its corner in level metres, texels per metre, 1 when it is cast.
    vec4 latticeSize; // Its texels in use.
};
layout(set = 3, binding = 1, std140) uniform Shading { // riot::paint::TerrainShading
    vec4 sun;     // Towards the light; w: the length of its x and y (1 when 0).
    vec4 light;   // Ambient, diffuse, shadow, bounce.
    vec4 sky;     // The sky's share of the ambient, its rim, the rim's power, toon steps.
    vec4 hole;    // Sky through a hole, its upward bias, the ambient it takes, the turn to its colour.
    vec4 misc;    // Grey of the hole walls, toon softness, 1 with a material, cavity amount.
    vec4 bounceColour, skyColour, holeColour; // Luma 1.
    vec4 red, gold, stainTint, cavityTint, satDust; // The material's colour rule.
    vec4 stainFade; // From, to; z: the ramp's domain (VMAX).
    vec4 shadowRay; // The shadows the rock casts (shadowMarch.frag); here unused.
    vec4 depths;    // The nearest depth, the depth of the surface's zero, the shadow's reach.
    vec4 ramp[192]; // The material's ramp: 256 colours (0..255), r g b one after another.
};
#include "lamp.glsl"

vec3 displayColor(vec3 c) {
    return mix(12.92 * c, 1.055 * pow(max(c, vec3(0)), vec3(1. / 2.4)) - .055, greaterThan(c, vec3(.0031308)));
}
float luma(vec3 c) {
    return dot(c, vec3(.299, .587, .114));
}
vec3 octahedral(vec2 p) {
    vec3 n = vec3(p, 1. - abs(p.x) - abs(p.y));
    float fold = max(-n.z, 0.);
    n.xy += mix(vec2(fold), vec2(-fold), greaterThanEqual(n.xy, vec2(0)));
    return normalize(n);
}
vec3 rampAt(int i) {
    int k = i * 3;
    return vec3(ramp[k >> 2][k & 3], ramp[(k + 1) >> 2][(k + 1) & 3], ramp[(k + 2) >> 2][(k + 2) & 3]);
}
// The shadow the rock casts at depth `z`: the lattice's four nearest texels, each by its distance and by how
// close its depth is to z, so that the shadow does not bleed across depth edges (the painter's bilateral
// sampling).
float castAt(float z) {
    if (lattice.w == 0.) {
        return 0.;
    }
    vec2 f = clamp((positionM - lattice.xy) * lattice.z - .5, vec2(0), latticeSize.xy - 1.001);
    ivec2 p = ivec2(f);
    vec2 t = f - vec2(p);
    vec4 weight = vec4((1. - t.x) * (1. - t.y), t.x * (1. - t.y), (1. - t.x) * t.y, t.x * t.y);
    const ivec2 corner[4] = ivec2[](ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 1));
    float sum = 0., closest = 1e30, shadow = 0.;
    int best = 0;
    for (int k = 0; k < 4; k++) {
        float zk = texelFetch(latticeDepth, p + corner[k], 0).r;
        if (zk >= 1e29) {
            weight[k] = 0.;
            continue;
        }
        float dz = zk - z;
        weight[k] /= 1. + .5 * dz * dz;
        sum += weight[k];
        if (abs(dz) < closest) {
            closest = abs(dz);
            best = k;
        }
    }
    if (sum < 1e-4) {
        return texelFetch(castShadow, p + corner[best], 0).r;
    }
    for (int k = 0; k < 4; k++) {
        shadow += texelFetch(castShadow, p + corner[k], 0).r * weight[k];
    }
    return shadow / sum;
}
// The direct light in steps with soft transitions.
float toon(float v) {
    float x = v * sky.w, f = floor(x), t = clamp((x - f - .5 + misc.y / 2.) / misc.y, 0., 1.);
    return (f + t * t * (3. - 2. * t)) / sky.w;
}
void main() {
    if (surface == 0.) {
        pixel = texture(picture, uv);
        pixel.rgb = displayColor(pixel.rgb);
        return;
    }
    vec4 g = texture(geometry, uv), l = texture(lighting, uv), m = texture(terms, uv);
    vec3 n = octahedral(g.xy * 2. - 1.);
    float factor = g.w * 4., oc = l.x, through = l.z;
    float shade = max(l.y, castAt(g.z * (65535. / 16.) + depths.y));
    float dl = max(dot(n, sun.xyz), 0.);
    if (sky.w != 0.) {
        dl = toon(dl);
    }
    float bv = n.y > 0. ? light.w * n.y * oc : 0.;
    float rv = 0.;
    if (sky.y != 0.) {
        rv = sky.y * oc * max(-(n.x * sun.x + n.y * sun.y) / sun.w, 0.) * pow(max(1. - n.z, 0.), sky.z);
    }
    float up = 1. - hole.y + hole.y * max(-n.y, 0.), hv = hole.x * through * up;
    float v0 = light.x * oc + light.y * dl * (1. - light.z * shade) * (.6 + .4 * oc) + bv + rv + hv;
    vec3 lamped = vec3(0); // The lamp's light, in the units of the shading value.
    if (lamp.w > 0.) {
        vec3 towards;
        vec3 received = lampLight(lamp, lampColour, positionM, towards);
        // Hollows the sky hardly reaches hide from the lamp as well.
        lamped = received * .85 * max(dot(n, towards), 0.) * (.35 + .65 * oc);
    }
    vec3 colour;
    if (misc.z == 0.) { // Clay
        colour = (v0 + lamped) * factor * vec3(238, 230, 218);
    } else {
        // The colour of the light: white, tinted by the shares of the bounce, the sky and the hole, and the
        // lamp's.
        float iv = v0 > 1e-4 ? 1. / v0 : 0.;
        float ss = (light.x * oc * sky.x + rv) * (1. - hole.z * through) * iv;
        vec3 tint = 1. + bv * iv * (bounceColour.rgb - 1.) + ss * (skyColour.rgb - 1.) + hv * iv * (holeColour.rgb - 1.);
        tint += (holeColour.rgb - tint) * min(1., hole.w * through * up);
        float lv = luma(lamped);
        if (lv > 0.) {
            tint = (tint * v0 + lamped) / (v0 + lv);
            v0 += lv;
        }
        // The colour rule (riot::terrain::paint::finishColour).
        float v = v0 * factor;
        float fade = clamp((v - stainFade.x) / (stainFade.y - stainFade.x), 0., 1.);
        float stain = m.y * (1. - fade * fade * (3. - 2. * fade));
        float cavity = clamp((1. - oc) / .7, 0., 1.) * misc.w;
        int i = int(clamp(v / stainFade.z * 255., 0., 255.));
        colour = rampAt(i) * (red.rgb + (gold.rgb - red.rgb) * m.x) * (1. + (stainTint.rgb - 1.) * stain) *
                 (1. + (cavityTint.rgb - 1.) * cavity);
        vec3 dust = luma(colour) * satDust.rgb;
        colour = max(dust + (colour - dust) * (m.z * 255. / 128.), 0.);
        colour = mix(colour, vec3(luma(colour)), misc.x * through);
        colour = min(colour * tint, 255.);
        // The plate's tone.
        colour = clamp(colour + luma(colour) * ((m.w * 255. - 128.) / 254.), 0., 255.);
    }
    pixel = vec4(min(colour, 255.) / 255., l.w);
}
