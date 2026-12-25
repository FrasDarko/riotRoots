#version 450
#extension GL_GOOGLE_include_directive : require
// The models' shadows on a texel of the shadow lattice, over those the rock and the buildings cast there
// (`under`, softened): in the sun (one channel), or built with LAMPS (lampModelShadow.frag) in each lamp's
// light (a channel each). Found from the models' capsules (capsules.glsl) for the point the texel shows at
// its depth, the most of the two.
layout(location = 0) out vec4 shadow;
layout(set = 2, binding = 0) uniform sampler2D depth;
layout(set = 2, binding = 1) uniform sampler2D under;
layout(set = 3, binding = 0, std140) uniform Casters {
    // Metres per texel; the depth of the gameplay plane and the metres per unit of depth; the view's rise.
    vec4 place;
    // The sun: the direction towards it (unit) and how far its rays go, metres. The lamps: their number.
    vec4 light;
    vec4 lampsAt[4]; // Lamp xy in the gameplay plane, reach, carrier or -1.
    vec4 halves;     // Half the length of each lamp that is a strip, metres.
    vec4 capsuleFrame;
    vec4 casters[32];
    vec4 capsules[192];
};
#include "strip.glsl"
#include "capsules.glsl"
#include "latticeDepth.glsl"

void main() {
    ivec2 here = ivec2(gl_FragCoord.xy);
    shadow = texelFetch(under, here, 0);
    float z = depthOf(texelFetch(depth, here, 0).r);
    if (z >= 1e29) {
        return;
    }
    // where the texel's point lies, from the lattice's corner: drawn rise x its depth higher
    float dz = (z - place.y) * place.z;
    vec2 drawn = (vec2(here) + .5) * place.x;
    vec3 p = vec3(drawn.x, drawn.y + place.w * dz, dz);
#ifdef LAMPS
    for (int i = 0; i < int(light.x); i++) {
        if (shadow[i] < 1.) {
            vec3 toLamp = vec3(lampsAt[i].xy, 0.) - p;
            shadow[i] = max(shadow[i], lampCapsulesShadow(p, toLamp, halves[i], lampsAt[i].z, -1, i));
        }
    }
#else
    shadow.r = max(shadow.r, capsulesShadow(p, light.xyz, light.w, -1, -1, 0.));
#endif
}
