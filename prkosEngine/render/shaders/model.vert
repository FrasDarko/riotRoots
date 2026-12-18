#version 450
// A model (prkos::model::Model, drawn as a prkos::paint::ModelInstance): skinned by its palette and placed in
// the level's oblique view, for its colour (model.frag) and for the sun's shadow lattice (modelDepth.frag).
// The palette takes the model to metres from the instance's origin in the level's axes: x right, y down, z
// away from the viewer. A point dz metres behind the gameplay plane is drawn rise x dz higher and lies
// dz x units per metre deeper than the plane, as the rock and the rooms do (prkos::Perspective). A model that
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
    // The view's rise; how far behind the gameplay plane the origin lies, metres.
    vec4 oblique;
};
layout(set = 1, binding = 1, std140) uniform Palette {
    vec4 rows[255]; // Each joint's matrix as three rows (prkos::model::JointMatrix): at most 85 joints.
};
layout(location = 0) out vec3 normalM;      // In the level's axes.
layout(location = 1) out vec4 tangentM;     // xyz in the level's axes; w the bitangent's sign.
layout(location = 2) out vec2 uv;
layout(location = 3) out vec2 positionM;    // Where it is drawn, metres from the centre of the target.
layout(location = 4) out float z;           // In the terrain's units.
layout(location = 5) out float depthMetres; // How far behind the gameplay plane, metres.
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
    gl_Position = vec4(positionM * view.zw, clamp((z - depths.z) * depths.w, 0., 1.), 1);
}
