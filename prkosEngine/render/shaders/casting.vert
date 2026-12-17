#version 450
// The vertices of a casting or a room (prkos::paint::Vertex), for its colour (casting.frag) and for the sun's
// shadow lattice (castingDepth.frag), which keeps the nearest depth of each texel.
layout(location = 0) in vec4 posUv;
layout(location = 1) in vec4 frame;
layout(location = 2) in vec2 cap;
layout(location = 3) in float depthM;
layout(location = 2) out vec2 capTransition;
layout(location = 3) out vec2 positionM;
layout(location = 4) out float z;
layout(location = 5) out float depthMetres; // How far behind the mesh's front, metres.
layout(set = 1, binding = 0, std140) uniform Projection {
    vec4 camera;
    // The depth of the mesh's front and the units per metre (the terrain's units, +z away from the viewer),
    // then the nearest depth of the shadow lattice and one over the depths it spans.
    vec4 depths;
};
layout(location = 0) out vec2 metres;
layout(location = 1) out vec4 surface;
void main() {
    // CPU subtracts island origin in binary64 before handing camera offsets to the GPU.
    vec2 point = posUv.xy;
    vec2 materialM = posUv.zw;
    z = depths.x + depthM * depths.y;
    gl_Position = vec4((point - camera.xy) * camera.zw, clamp((z - depths.z) * depths.w, 0., 1.), 1);
    metres = materialM;
    surface = frame;
    capTransition = cap;
    positionM = point;
    depthMetres = depthM;
}
