#version 450
layout(location = 0) in vec4 posUv;
layout(location = 1) in vec4 frame;
layout(location = 2) in vec2 cap;
layout(location = 2) out vec2 capTransition;
layout(location = 3) out vec2 positionM;
layout(set = 1, binding = 0, std140) uniform Projection {
    vec4 camera;
#ifdef TERRAIN_MATERIAL
    vec4 depth;
#endif
};
layout(location = 0) out vec2 metres;
layout(location = 1) out vec4 surface;
void main() {
    // CPU subtracts island origin in binary64 before handing camera offsets to the GPU.
    vec2 point = posUv.xy;
    vec2 materialM = posUv.zw;
#ifdef TERRAIN_MATERIAL
    // Positions store the full envelope. A presentation-only width change displaces
    // both the edge and its metric material coordinate by the same world distance.
    // Role 6 stores local shelter in cap.x. Its face stays fixed when tread width changes.
    float depthOffset = cap.y < 6. ? cap.x : 0.;
    float delta = (depth.x - 1.) * depthOffset;
    point.y += delta;
    // On the exposed top, moving away from contact reveals the upper face of the
    // bed. Flip this short metric interval at its contact instead of stretching a face texture.
    materialM.y += delta - 2.35 * (depthOffset + delta);
#endif
    gl_Position = vec4((point - camera.xy) * camera.zw, 0, 1);
    metres = materialM;
    surface = frame;
    capTransition = cap;
    positionM = point;
}
