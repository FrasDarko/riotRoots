#version 450
layout(location = 0) in vec4 posUv;
layout(location = 1) in vec4 frame;
layout(location = 2) in vec2 cap;
layout(location = 2) out vec2 capTransition;
layout(location = 3) out vec2 positionM;
layout(set = 1, binding = 0, std140) uniform Projection {
    vec4 camera;
};
layout(location = 0) out vec2 metres;
layout(location = 1) out vec4 surface;
void main() {
    // CPU subtracts island origin in binary64 before handing camera offsets to the GPU.
    vec2 point = posUv.xy;
    vec2 materialM = posUv.zw;
    gl_Position = vec4((point - camera.xy) * camera.zw, 0, 1);
    metres = materialM;
    surface = frame;
    capTransition = cap;
    positionM = point;
}
