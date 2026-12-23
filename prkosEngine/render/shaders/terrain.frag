#version 450
#extension GL_GOOGLE_include_directive : require
// A terrain tile painted as its surface (prkos::terrain::paint::Surface), lit here: the shading of paintTile()
// (with the material's colour rule, or for the OchreV1 look the albedo of the surface in linear light)
// under the level's sun, the same picture to within the rounding of the surface (the terrain tests light it
// again the same way) and the shadows rock and buildings cast on the GPU, with the lamps' light added to the
// shading value as the sun's is, in their shadows. Under the sky's light (prkos::paint::SkyLight) the sun's
// direction is the sky's and its light and the ambient light take the sky's strengths and colours. What
// buildings set into the terrain take of the rock (terrainCut.glsl) is not drawn. A tile painted as a mask of
// that look is shown as it is.
layout(location = 0) in vec2 uv;
layout(location = 1) in vec2 positionM;
layout(location = 0) out vec4 pixel;
layout(set = 2, binding = 0) uniform sampler2D geometry; // Octahedral normal u and v, depth, value factor / 4.
layout(set = 2, binding = 1) uniform sampler2D lighting; // Occlusion, shadow, hole sky, coverage.
layout(set = 2, binding = 2) uniform sampler2D terms;    // Warmth, stain, saturation, tone (albedo, rim; a mask).
// The shadow lattice (shadow.glsl): the sun's softened cast shadow, its depth (far where empty) and the
// lamps' shadows.
layout(set = 2, binding = 3) uniform sampler2D castShadow;
layout(set = 2, binding = 4) uniform sampler2D latticeDepth;
layout(set = 2, binding = 5) uniform sampler2D lampShadow;
layout(set = 2, binding = 6) uniform sampler2D cutField; // terrainCut.glsl, sampled texel by texel.
layout(set = 3, binding = 0, std140) uniform Light {
    vec4 lattice;     // The shadow lattice: its corner in level metres, texels per metre, 1 when it is cast.
    vec4 latticeSize; // Its texels in use; 1 when the lamps' shadows are cast.
    vec4 lampFrame;   // The lamps (lamp.glsl), in level metres.
    vec4 lamps[8];
    // The sky's light: of the ambient light and of the sun's, the colour at a luma of one and the strength.
    vec4 skyLight, sunLight;
};
layout(set = 3, binding = 1, std140) uniform Shading { // prkos::paint::TerrainShading
    vec4 sun;     // Towards the light; w: the length of its x and y (1 when 0).
    vec4 light;   // Ambient, diffuse, shadow, bounce.
    vec4 sky;     // The sky's share of the ambient, its rim, the rim's power, toon steps.
    vec4 hole;    // Sky through a hole, its upward bias, the ambient it takes, the turn to its colour.
    vec4 misc;    // Hole walls' grey, toon softness, 1 with a material (2: OchreV1, 3: its mask), cavity amount or rock rim.
    vec4 bounceColour, skyColour, holeColour; // Luma 1.
    vec4 red, gold, stainTint, cavityTint, satDust; // The material's colour rule.
    vec4 stainFade; // From, to; z: the ramp's domain (VMAX).
    vec4 shadowRay; // The shadows the rock casts (shadowMarch.frag); here unused.
    vec4 depths;    // The nearest depth, the depth of the surface's zero, the shadow's reach, exposed bed fill.
    vec4 ramp[192]; // The material's ramp: 256 colours (0..255), r g b one after another.
};
layout(set = 3, binding = 2, std140) uniform Cut { // terrainCut.glsl
    vec4 cutFrame, cutSize, cutView;
};
#include "lamp.glsl"
#include "shadow.glsl"
#include "terrainCut.glsl"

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
// sRGB and linear light (OchreV1: prkos::terrain::paint::ochre).
vec3 linearOf(vec3 c) {
    return mix(c / 12.92, pow((c + .055) / 1.055, vec3(2.4)), greaterThan(c, vec3(.04045)));
}
vec3 srgbOf(vec3 c) {
    c = clamp(c, 0., 1.);
    return mix(c * 12.92, 1.055 * pow(c, vec3(1. / 2.4)) - .055, greaterThan(c, vec3(.0031308)));
}
// The direct light in steps with soft transitions.
float toon(float v) {
    float x = v * sky.w, f = floor(x), t = clamp((x - f - .5 + misc.y / 2.) / misc.y, 0., 1.);
    return (f + t * t * (3. - 2. * t)) / sky.w;
}
void main() {
    vec4 g = texture(geometry, uv), l = texture(lighting, uv), m = texture(terms, uv);
    if (misc.z == 3.) {
        pixel = vec4(m.rgb, l.w);
        return;
    }
    vec3 n = octahedral(g.xy * 2. - 1.);
    float factor = g.w * 4., oc = l.x, through = l.z;
    float z = g.z * (65535. / 16.) + depths.y, sunCast;
    if (rockCut(cutField, cutFrame, cutSize, cutView, positionM, z) == rockTaken) {
        discard;
    }
    vec4 lampCast;
    latticeShadows(castShadow, lampShadow, latticeDepth, lattice, latticeSize.xy, positionM, z,
                   latticeSize.z != 0., sunCast, lampCast);
    float scatter = 0.;
    if (misc.z == 2. && depths.w > 0.) {
        // Surface::material.a interpolates from exposed bed to rock to walk plate.
        // Reduce only the distant cast. Local self-shadow, cave light and AO remain in l.
        float bed = max(0., 1. - m.w * (255. / 128.));
        float plate = max(0., (m.w * 255. - 128.) / 127.);
        scatter = depths.w * bed;
        sunCast *= 1. - scatter;
        m.w = mix(misc.w, 1., plate);
    }
    float shade = max(l.y, sunCast);
    float dl = max(dot(n, sun.xyz), 0.);
    if (sky.w != 0.) {
        dl = mix(toon(dl), dl, scatter);
    }
    float bv = n.y > 0. ? light.w * n.y * oc : 0.;
    float rv = 0.;
    if (sky.y != 0.) {
        rv = sky.y * oc * max(-(n.x * sun.x + n.y * sun.y) / sun.w, 0.) * pow(max(1. - n.z, 0.), sky.z);
        if (misc.z == 2.) { // OchreV1: the share of the rim the face keeps
            rv *= m.w;
        }
    }
    float up = 1. - hole.y + hole.y * max(-n.y, 0.), hv = hole.x * through * up;
    // The ambient light, the sky's rim and the sky through a hole come from the sky; the direct light and
    // its bounce from the sun.
    float ambient = light.x * oc * skyLight.w, direct = light.y * dl * (1. - light.z * shade) * (.6 + .4 * oc);
    direct *= sunLight.w;
    bv *= sunLight.w;
    rv *= skyLight.w;
    hv *= skyLight.w;
    float v0 = ambient + direct + bv + rv + hv;
    float iv = v0 > 1e-4 ? 1. / v0 : 0.;
    // the colour of the sky's light, white in the level's own
    vec3 hue = vec3(1);
    if (skyLight != vec4(1) || sunLight != vec4(1)) {
        hue = ((ambient + rv + hv) * skyLight.rgb + (direct + bv) * sunLight.rgb) * iv;
    }
    // The lamps' light, in the units of the shading value: as the sun's, in their shadows.
    vec3 lamped = vec3(0);
    for (int i = 0; i < int(lampFrame.z); i++) {
        vec3 towards;
        vec3 received = lampLight(i, positionM, z, towards);
        lamped += received * light.y * max(dot(n, towards), 0.) * (1. - light.z * lampCast[i]) * (.6 + .4 * oc);
    }
    vec3 colour;
    if (misc.z == 0.) { // Clay
        colour = (v0 * hue + lamped) * factor * vec3(238, 230, 218);
    } else {
        // The colour of the light: white, tinted by the shares of the bounce, the sky and the hole, by the sky's
        // light, and the lamp's.
        float ss = (ambient * sky.x + rv) * (1. - hole.z * through) * iv;
        vec3 tint = 1. + bv * iv * (bounceColour.rgb - 1.) + ss * (skyColour.rgb - 1.) + hv * iv * (holeColour.rgb - 1.);
        tint += (holeColour.rgb - tint) * min(1., hole.w * through * up);
        tint *= hue;
        float lv = luma(lamped);
        if (lv > 0.) {
            tint = (tint * v0 + lamped) / (v0 + lv);
            v0 += lv;
        }
        float v = v0 * factor;
        if (misc.z == 2.) {
            // OchreV1: the albedo (sRGB, the plate's tone in it) lit once, in linear light.
            colour = srgbOf(linearOf(m.rgb) * v * tint) * 255.;
        } else {
            // The colour rule (prkos::terrain::paint::finishColour).
            float fade = clamp((v - stainFade.x) / (stainFade.y - stainFade.x), 0., 1.);
            float stain = m.y * (1. - fade * fade * (3. - 2. * fade));
            float cavity = clamp((1. - oc) / .7, 0., 1.) * misc.w;
            int i = int(clamp(v / stainFade.z * 255., 0., 255.));
            colour = rampAt(i) * (red.rgb + (gold.rgb - red.rgb) * m.x) *
                     (1. + (stainTint.rgb - 1.) * stain) * (1. + (cavityTint.rgb - 1.) * cavity);
            vec3 dust = luma(colour) * satDust.rgb;
            colour = max(dust + (colour - dust) * (m.z * 255. / 128.), 0.);
            colour = mix(colour, vec3(luma(colour)), misc.x * through);
            colour = min(colour * tint, 255.);
            // The plate's tone.
            colour = clamp(colour + luma(colour) * ((m.w * 255. - 128.) / 254.), 0., 255.);
        }
    }
    pixel = vec4(min(colour, 255.) / 255., l.w);
}
