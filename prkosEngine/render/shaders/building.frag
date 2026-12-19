#version 450
#extension GL_GOOGLE_include_directive : require
// A triangle of the buildings set into the terrain (building.vert), in the colour it was lit with in full sun,
// less what the sun's shadows take, and with the lamps' light on the material's own colour (lamp.glsl), in
// their shadows: those rock, rooms, models and the buildings themselves cast on the shadow lattice
// (shadow.glsl). A shadow takes as much of a light as on the rock (Light::light) and leaves the ambient. Under
// the sky's light (prkos::paint::SkyLight) the colour's share of the ambient light tells how much of it the
// surface takes, and its normal how much of the direct light.
layout(location = 0) in vec4 shade; // Alpha: the share of the colour that is the sun's light.
layout(location = 1) in vec2 positionM;
layout(location = 2) in vec4 facing; // The normal; w: how brightly the colour is lit.
layout(location = 4) in float z;
layout(location = 0) out vec4 pixel;
layout(set = 2, binding = 0) uniform sampler2D castShadow;   // The sun's softened shadow.
layout(set = 2, binding = 1) uniform sampler2D latticeDepth; // Far where empty.
layout(set = 2, binding = 2) uniform sampler2D lampShadow;   // The lamps', one in each channel.
layout(set = 3, binding = 0, std140) uniform Light {
    vec4 lattice;     // The shadow lattice: its corner in level metres, texels per metre, 1 when it is cast.
    vec4 latticeSize; // Its texels in use; 1 when the lamps' shadows are cast.
    vec4 light; // y: what a lamp as strong as the sun adds to a surface facing it, of full light; z: how much
                // of a light its shadow takes, as on the rock.
    vec4 lampFrame; // The lamps (lamp.glsl), in level metres.
    vec4 lamps[8];
    // The sky's light: of the ambient light and of the sun's, the colour at a luma of one and the strength;
    // towards it, and how strong the direct light on a surface facing it is against the ambient (0: the
    // level's own light, which the colour was lit with).
    vec4 skyLight, sunLight, skyTowards;
};
#include "lamp.glsl"
#include "shadow.glsl"
void main() {
    float sunCast;
    vec4 lampCast;
    latticeShadows(castShadow, lampShadow, latticeDepth, lattice, latticeSize.xy, positionM, z,
                   latticeSize.z != 0., sunCast, lampCast);
    vec3 n = normalize(facing.xyz), lit = vec3(1. - shade.a * light.z * sunCast);
    if (skyTowards.w != 0.) {
        float direct = skyTowards.w * max(dot(n, skyTowards.xyz), 0.) * (1. - light.z * sunCast);
        lit = (1. - shade.a) * (skyLight.w * skyLight.rgb + direct * sunLight.w * sunLight.rgb);
    }
    vec3 colour = shade.rgb * lit;
    if (lampFrame.z > 0.) {
        vec3 lamped = vec3(0);
        for (int i = 0; i < int(lampFrame.z); i++) {
            vec3 towards;
            vec3 received = lampLight(i, positionM, z, towards);
            lamped += received * max(dot(n, towards), 0.) * (1. - light.z * lampCast[i]);
        }
        colour = compressed(colour + shade.rgb / max(facing.w, .01) * light.y * lamped);
    }
    pixel = vec4(colour, 1);
}
