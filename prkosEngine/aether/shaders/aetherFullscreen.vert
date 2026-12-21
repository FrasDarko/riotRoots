#version 450
// One triangle over the whole target, for fogFilm.frag and composite.frag. uv (0, 0) is the target's
// top-left, as the plane's y grows downwards.
layout(location = 0) out vec2 uv;

void main() {
    uv = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    gl_Position = vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0); // SDL GPU: NDC y up, uv y down
}
