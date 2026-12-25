#version 450
#extension GL_GOOGLE_include_directive : require
// A model (prkos::model::Model, drawn as a prkos::paint::ModelInstance): skinned by its palette and placed in
// the level's oblique view for its colour (model.frag), with the shadows on each vertex.
// The palette takes the model to metres from the instance's origin in the level's axes: x right, y down, z
// away from the viewer. A point dz metres behind the gameplay plane is drawn rise x dz higher and lies
// dz x units per metre deeper than the plane, as the rock and the buildings do (prkos::Perspective). A model that
// is not skinned has one joint, so rigid models take the same path.
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec4 tangent;
layout(location = 3) in vec2 texcoord;
layout(location = 4) in uvec4 joints;
layout(location = 5) in vec4 weights;
layout(set = 1, binding = 0, std140) uniform Placement {
    // The instance's origin less the centre of the target, metres; 2 x pixels per metre over the target's
    // width, and minus the same over its height.
    vec4 view;
    // The depth of the gameplay plane and the units per metre (the terrain's units, +z away from the viewer);
    // the depth drawn at 0 and one over the depths drawn between 0 and 1.
    vec4 depths;
    // The view's rise; how far behind the gameplay plane the origin lies, metres; its index into `casters`
    // (it casts no shadow on itself), or -1.
    vec4 oblique;
};
layout(set = 1, binding = 1, std140) uniform Palette {
    vec4 rows[255]; // Each joint's matrix as three rows (prkos::model::JointMatrix): at most 85 joints.
};
// The level's light as model.frag takes it (surfaceLight.glsl's Sun), in the frame `view` is measured in.
layout(set = 1, binding = 2, std140) uniform Sun {
    vec4 lattice;     // The shadow lattice's corner, its texels per metre, 1 when cast.
    vec4 latticeSize; // Its texels in use; 1 when the lamps' shadows are cast.
    vec4 light;
    vec4 lampFrame; // The view's rise, metres per unit of depth, the number of lamps.
    vec4 lamps[8];  // Two for each: where it is drawn, its depth and its reach in metres; its colour, and
                    // the shadow weight.
    vec4 daylight;
    vec4 daylightFrame;
    vec4 skyLight, sunLight;
    vec4 lampCones[4];
    vec4 nightLight;
    vec4 lampHalves; // Half the length of each lamp that is a strip, metres.
};
// The models' capsules (capsules.glsl) and the direction towards the sun as they lie (unit), how far its
// rays go, metres.
layout(set = 1, binding = 3, std140) uniform Shadows {
    vec4 sunWorld;
    vec4 capsuleFrame;
    vec4 casters[32];
    vec4 capsules[192];
};
// The shadows the rock and the buildings cast at each end of each capsule (modelSamples.frag).
layout(set = 0, binding = 0) uniform sampler2D capsuleShadows;
layout(location = 0) out vec3 normalM;      // In the level's axes.
layout(location = 1) out vec4 tangentM;     // xyz in the level's axes; w the bitangent's sign.
layout(location = 2) out vec2 uv;
layout(location = 3) out vec2 positionM;    // Where it is drawn, metres from the centre of the target.
layout(location = 4) out float z;           // In the terrain's units.
layout(location = 5) out float depthMetres; // How far behind the gameplay plane, metres.
layout(location = 6) out float sunShadow;   // The shadows on it, 0 to 1 (castOn): the sun's,
layout(location = 7) out vec4 lampShadows; // and each lamp's.
#include "strip.glsl"
#include "capsules.glsl"

// The shadows on the point `p` (as the capsules lie) of the model `self` (an index into `casters`, or -1),
// drawn `z` deep: of the sun (`sun`) and of each lamp (`lamp`), from 0 to 1. Those the rock and the buildings
// cast, spread from the ends of its own capsules: along each, mixed by how near it lies (a point within one
// takes most of it). Those of the other models, from their capsules.
void castOn(vec3 p, float z, int self, out float sun, out vec4 lamp) {
    sun = 0.;
    lamp = vec4(0);
    if (lattice.w == 0.) {
        return;
    }
    if (self >= 0) {
        vec4 range = casters[2 * self + 1];
        float total = 0.;
        for (int i = int(range.x); i < int(range.x + range.y); i++) {
            vec4 a = capsules[2 * i];
            vec3 e = capsules[2 * i + 1].xyz - a.xyz;
            float u = clamp(dot(p - a.xyz, e) / max(dot(e, e), 1e-8), 0., 1.);
            float gap = max(length(p - a.xyz - u * e) - a.w, 0.) + .25 * a.w;
            float weight = 1. / (gap * gap);
            sun += weight * mix(texelFetch(capsuleShadows, ivec2(2 * i, 0), 0).r,
                                texelFetch(capsuleShadows, ivec2(2 * i + 1, 0), 0).r, u);
            if (latticeSize.z != 0.) {
                lamp += weight * mix(texelFetch(capsuleShadows, ivec2(2 * i, 1), 0),
                                     texelFetch(capsuleShadows, ivec2(2 * i + 1, 1), 0), u);
            }
            total += weight;
        }
        sun /= max(total, 1e-12);
        lamp /= max(total, 1e-12);
    }
    sun = max(sun, capsulesShadow(p, sunWorld.xyz, sunWorld.w, self, -1, 0.));
    for (int i = 0; i < int(lampFrame.z); i++) {
        vec4 hangs = lamps[2 * i]; // where it is drawn, its depth, its reach in metres
        float lampDz = p.z + (hangs.z - z) * lampFrame.y;
        vec3 to = vec3(hangs.xy + vec2(0., lampFrame.x * lampDz), lampDz) - p;
        lamp[i] = max(lamp[i], lampCapsulesShadow(p, to, lampHalves[i], hangs.w, self, i));
    }
}

void main() {
    // The joints' matrices blended by weight (linear blend skinning).
    vec4 r0 = vec4(0), r1 = vec4(0), r2 = vec4(0);
    for (int k = 0; k < 4; k++) {
        int j = 3 * int(joints[k]);
        r0 += weights[k] * rows[j];
        r1 += weights[k] * rows[j + 1];
        r2 += weights[k] * rows[j + 2];
    }
    vec4 p = vec4(position, 1);
    vec3 at = vec3(dot(r0, p), dot(r1, p), dot(r2, p));
    normalM = vec3(dot(r0.xyz, normal), dot(r1.xyz, normal), dot(r2.xyz, normal));
    tangentM = vec4(dot(r0.xyz, tangent.xyz), dot(r1.xyz, tangent.xyz), dot(r2.xyz, tangent.xyz), tangent.w);
    uv = texcoord;

    float dz = oblique.y + at.z;
    positionM = view.xy + vec2(at.x, at.y - oblique.x * dz);
    z = depths.x + dz * depths.y;
    depthMetres = dz;
    castOn(vec3(positionM.x, positionM.y + oblique.x * dz, dz), z, int(oblique.z), sunShadow, lampShadows);
    gl_Position = vec4(positionM * view.zw, clamp((z - depths.z) * depths.w, 0., 1.), 1);
}
