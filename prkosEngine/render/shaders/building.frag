#version 450
#extension GL_GOOGLE_include_directive : require
// A triangle of the buildings set into the terrain (building.vert) in their material (buildingMaterial.glsl),
// lit by the level's light: an ambient part and the sun's on the normal the material's relief gives, less what
// the sun's shadows take, and the lamps' light (lamp.glsl), in their shadows: those rock, models and the
// buildings themselves cast on the shadow lattice (shadow.glsl). A shadow takes as much of a light as on the
// rock (Light::light) and leaves the ambient. Inside a hollow there is less of the level's light, not of the
// lamps'. Under the sky's light (prkos::paint::SkyLight) the ambient and the direct light are the sky's.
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
};
#include "buildingMaterial.glsl"
#define LAMP_BINDING 6
#include "lamp.glsl"
#include "shadow.glsl"
vec3 displayColor(vec3 linearColor) {
    return mix(12.92 * linearColor, 1.055 * pow(max(linearColor, vec3(0)), vec3(1. / 2.4)) - .055,
               greaterThan(linearColor, vec3(.0031308)));
}
// Looking through the rear wall, only empty samples of the shadow lattice show sky.
// Each step towards the source crosses a different part of the window. An intervening
// sill, partition or storey cuts the beam before it can enter the neighbouring room.
vec3 throughWindows(vec3 own, vec3 normal) {
    float back = latticeSize.w;
    float surface = clamp(materialAt.z, 0., back);
    vec2 dir = skyTowards.xy / max(.05, -skyTowards.z);
    dir.y -= lampFrame.x; // the rear of the oblique projection is drawn higher
    vec2 start = (positionM - lattice.xy) * lattice.z;
    vec2 offset = dir * (back * lattice.z);
    float scatter = 0.;
    float depthAtFront = z - materialAt.z / lampFrame.y;
    float toWall = 1. - surface / back;
    // The projected sill should stay smooth even when a footprint spans many pixels.
    // Sample the surface separately so its shadow is independent of the fog step size.
    vec2 hit = start + offset * toWall;
    float direct = 0.;
    if (all(greaterThanEqual(hit, vec2(1))) && all(lessThan(hit, latticeSize.xy - 1.))) {
        vec4 sky = step(vec4(1e29), textureGather(latticeDepth, hit / vec2(textureSize(latticeDepth, 0)), 0));
        vec2 f = fract(hit - .5);
        direct = mix(mix(sky.w, sky.z, f.x), mix(sky.x, sky.y, f.x), f.y);
    }
    int steps = int(clamp(ceil(length(offset) * .28), 5., 32.));
    float ds = 1. / float(steps);
    for (int i = 0; i < steps; ++i) {
        float t = (float(i) + .5) * ds;
        vec2 p = start + offset * t;
        if (any(lessThan(p, vec2(0))) || any(greaterThanEqual(p, latticeSize.xy))) break;
        float depth = texelFetch(latticeDepth, ivec2(p), 0).r;
        if (depth < depthAtFront + .12 / lampFrame.y) {
            if (t <= toWall) direct = 0.;
            break;
        }
        scatter += step(1e29, depth) * clamp((t - toWall) * float(steps) + .5, 0., 1.);
    }
    float shaft = scatter * (1. - exp(-skyTowards.w * back)) * ds;
    float incidence = max(dot(normal, skyTowards.xyz), 0.);
    return sunLight.rgb * sunLight.w * (shaft * .64 + own * direct * incidence * 1.65);
}

void main() {
    vec3 n = normalize(facing.xyz);
    vec3 own = displayColor(ceramicAt(materialAt, n, facing.w, settledThere, positionM));
    float sunCast;
    vec4 lampCast;
    latticeShadows(castShadow, lampShadow, latticeDepth, lattice, latticeSize.xy, positionM, z,
                   latticeSize.z != 0., sunCast, lampCast);
    float direct = light.w * max(dot(n, skyTowards.xyz), 0.) * (1. - light.z * sunCast);
    vec3 lit = light.x * skyLight.w * skyLight.rgb + direct * sunLight.w * sunLight.rgb;
    vec3 colour = own * facing.w * lit;
    if (latticeSize.w > 0. && materialAt.z > .02) {
        colour += throughWindows(own, n);
    }
    if (lampFrame.z > 0.) {
        vec3 ignored;
        vec3 lamped = tiledLight(n, z, 0., ignored);
        for (int i = 0; i < int(lampFrame.z); i++) {
            vec3 towards;
            vec3 received = lampLight(i, positionM, z, towards);
            lamped += received * max(dot(n, towards), 0.) * (1. - light.z * lampCast[i] * lamps[2*i+1].w);
        }
        colour = compressed(colour + own * light.y * lamped);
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
