#version 450
#extension GL_GOOGLE_include_directive : require
// A triangle of the buildings set into the terrain (building.vert) in their material (buildingMaterial.glsl),
// lit by the level's light: an ambient part and the sun's on the normal the material's relief gives, less what
// the sun's shadows take, and the lamps' light (lamp.glsl), in their shadows: those rock, models and the
// buildings themselves cast on the shadow lattice (shadow.glsl). A shadow takes as much of a light as on the
// rock (Light::light) and leaves the ambient. Inside a hollow there is less of the level's light, not of the
// lamps'. Under the sky's light (prkos::paint::SkyLight) the ambient and the direct light are the sky's; under
// the ground without windows it is always night (daylight.glsl). Lamps cast into the buildings are of metal and
// glass instead (fixture.glsl), which shine, and their glass gives light.
layout(location = 0) in vec3 materialAt;
layout(location = 1) in vec2 positionM;
layout(location = 2) in vec4 facing; // The geometry's normal; w: how open the place lies to the level's light.
layout(location = 3) in vec4 settledThere; // building.vert.
layout(location = 4) in float z;
layout(location = 0) out vec4 pixel;
layout(set = 2, binding = 0) uniform sampler2D castShadow;     // The sun's softened shadow.
layout(set = 2, binding = 1) uniform sampler2D latticeDepth;   // Far where empty.
layout(set = 2, binding = 2) uniform sampler2D lampShadow;     // The lamps', one in each channel.
layout(set = 2, binding = 3) uniform sampler2D ceramicSurface; // Tone; nothing; the slopes of its height.
layout(set = 2, binding = 4) uniform sampler2D ceramicWear;    // Growth of chips and scratches; the chips' slopes.
layout(set = 2, binding = 5) uniform sampler2D ceramicSkin;    // The slopes of its skin, as drawn (buildingSkin.frag).
layout(set = 2, binding = 6) uniform sampler2D daylightMap;    // Where day comes (daylight.glsl).
layout(set = 3, binding = 0, std140) uniform Light {
    vec4 lattice;     // The shadow lattice: its corner in level metres, texels per metre, 1 when it is cast.
    vec4 latticeSize; // Texels in use, lamp shadows, rear wall depth in metres.
    // The ambient light; what a lamp as strong as the sun adds to a surface facing it; how much of a light its
    // shadow takes, as on the rock; the sun's light on a surface facing it. Of full light.
    vec4 light;
    vec4 lampFrame; // The lamps (lamp.glsl), in level metres.
    vec4 lamps[8];
    // The sky's light: of the ambient light and of the sun's, the colour at a luma of one and the strength;
    // towards it and the density of the air lit through the rear wall.
    vec4 skyLight, sunLight, skyTowards;
    // How much of the sky's direct light comes round to the front; how far the gameplay plane lies behind the
    // building's front, metres.
    vec4 fill;
    vec4 lampCones[4]; // Where each shines and the cosine of half its opening (lamp.glsl).
    vec4 daylight, daylightNodes; // daylight.glsl, in level metres.
    vec4 nightLight;              // The ambient light where it is always night, as skyLight.
    vec4 lampHalves;              // Half the length of each lamp that is a strip, metres.
};
layout(set = 3, binding = 2, std140) uniform Casters { // The models' capsules (capsules.glsl), level metres.
    vec4 capsuleFrame;
    vec4 casters[32];
    vec4 capsules[192];
};
#include "buildingMaterial.glsl"
#define LAMP_BINDING 7
#include "lamp.glsl"
#define FIXTURE_BINDING 8
#include "fixture.glsl"
#include "shadow.glsl"
#include "daylight.glsl"
#include "strip.glsl"
#include "capsules.glsl"
#include "rearWindows.glsl"
vec3 displayColor(vec3 linearColor) {
    return mix(12.92 * linearColor, 1.055 * pow(max(linearColor, vec3(0)), vec3(1. / 2.4)) - .055,
               greaterThan(linearColor, vec3(.0031308)));
}
// What the light from behind sends in through the rear windows: onto the surface, less the shadows of the
// characters standing in it, and into the air in front of it. Only what the structure keeps out of the direct
// light (`shadowed`) takes it: a bridge under the open sky is lit once.
vec3 throughWindows(vec3 own, vec3 normal, float shadowed) {
    vec2 lit = rearWindowLight(latticeDepth, lattice, latticeSize.xy, positionM, z, materialAt.z, latticeSize.w,
                               skyTowards.xyz, lampFrame.y, lampFrame.x, skyTowards.w > 0.);
    float shaft = lit.y * (1. - exp(-skyTowards.w * latticeSize.w));
    float direct = lit.x * max(dot(normal, skyTowards.xyz), 0.);
    if (direct > 0. && capsuleFrame.x > 0.) {
        float dz = materialAt.z - fill.y;
        vec3 at = vec3(positionM.x, positionM.y + lampFrame.x * dz, dz);
        vec3 there = normalize(vec3(skyTowards.xy, -skyTowards.z));
        direct *= 1. - capsulesShadow(at, there, 6., -1, -1, 0.);
    }
    return sunLight.rgb * sunLight.w * (shaft * .64 + own * direct * shadowed * 1.65);
}

void main() {
    vec3 n = normalize(facing.xyz);
    bool ceramic = facing.w > 0.; // else a lamp's metal or glass; alike over a triangle
    float open = facing.w, exponent = 0.;
    vec3 own;
    Fixture fixture;
    if (ceramic) {
        own = displayColor(ceramicAt(materialAt, n, facing.w, settledThere, positionM));
    } else {
        fixture = fixtureOf(settledThere);
        own = displayColor(fixture.own);
        open = fixture.open;
        exponent = fixture.exponent;
    }
    float sunCast;
    vec4 lampCast;
    latticeShadows(castShadow, lampShadow, latticeDepth, lattice, latticeSize.xy, positionM, z,
                   latticeSize.z != 0., sunCast, lampCast);
    float direct = light.w * max(dot(n, skyTowards.xyz), 0.) * (1. - light.z * sunCast) +
                   light.w * fill.x * max(dot(n, frontOf(skyTowards.xyz)), 0.);
    // (in the plane of the level, as much lower as it is drawn higher for lying further back)
    float day = daylightAt(daylightMap, daylight, daylightNodes.xy,
                           positionM + vec2(0., lampFrame.x * (materialAt.z - fill.y))).z;
    vec3 lit = light.x * mix(nightLight.w * nightLight.rgb, skyLight.w * skyLight.rgb, day) +
               day * direct * sunLight.w * sunLight.rgb;
    vec3 colour = own * open * lit;
    if (!ceramic) {
        float smoothness = clamp(fixture.shine, 0., 1.);
        colour *= roomSeen(n, smoothness) * (1. - .6 * fixture.burning);
        vec3 halfway = normalize(vec3(-.35, -.75, 1.));
        vec3 shone = mix(vec3(1), own, fixture.metallic);
        float edge = pow(1. - clamp(n.z, 0., 1.), 3.);
        colour += open * dot(lit, vec3(.3333)) *
                  (shone * fixture.shine * pow(max(dot(n, halfway), 0.), exponent) + fixture.rim * 3. * edge);
    }
    if (latticeSize.w > 0.) {
        colour += throughWindows(own, n, sunCast);
    }
    if (lampFrame.z > 0.) {
        vec3 shone;
        // Metal hangs right by a large bright body and before a lit wall: light comes round to its far side.
        float wrap = ceramic ? 0. : .45;
        vec3 lamped = tiledLight(n, z, exponent, wrap, shone);
        for (int i = 0; i < int(lampFrame.z); i++) {
            vec3 towards;
            vec3 received = lampLight(i, positionM, z, towards);
            received *= 1. - light.z * lampCast[i] * lamps[2*i+1].w;
            lamped += received * facingLight(n, towards, wrap);
            if (exponent > 0.) {
                shone += received * pow(max(dot(n, normalize(towards + vec3(0, 0, 1))), 0.), exponent);
            }
        }
        if (ceramic) {
            colour += own * light.y * lamped;
        } else {
            // A lamp hangs right by its own light: what it takes of it levels off, or its metal would lose its
            // shape. Glass lets most light through, and what burns outshines the rest.
            float most = max(max(lamped.r, lamped.g), lamped.b), shines = max(max(shone.r, shone.g), shone.b);
            colour += light.y * (own * lamped * (fixture.glass ? .3 : 1.) / (1. + .55 * light.y * most) +
                                 mix(vec3(1), own, fixture.metallic) * fixture.shine * shone /
                                     (1. + light.y * shines)) *
                      (1. - fixture.burning);
        }
        colour = compressed(colour);
    }
    if (!ceramic && fixture.burning > 0.) {
        colour = compressed(colour + displayColor(glow(fixture, n)));
    }
    // Inspection channels (prkos::paint::View).
    int view = int(pigments[3].w);
    if (view == 1) {
        colour = vec3(.65);
    } else if (view == 2) {
        colour = own;
    } else if (view == 3) {
        // slanting bands, half a metre wide square to their planes, one in four marked: where they break, the
        // surface's place in space does
        float band = dot(materialAt, vec3(.57735));
        float width = max(fwidth(band), 1e-5);
        float dark = clamp((.25 - abs(fract(band) - .5)) / width + .5, 0., 1.);
        colour = mix(vec3(.86, .70, .36), vec3(.20, .41, .44), dark);
        colour = mix(colour, vec3(.75, .25, .2), dark * step(.75, fract(floor(band) / 4.)));
    } else if (view == 4) {
        colour = vec3(n.x, -n.y, n.z) * .5 + .5;
    } else if (view == 5) {
        colour = vec3(dot(colour, vec3(.2126, .7152, .0722)));
    }
    pixel = vec4(colour, 1);
}
