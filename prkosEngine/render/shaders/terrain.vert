#version 450
// A painted terrain tile (prkos::paint::TerrainQuad): two triangles over its rectangle, no vertex buffer.
layout(set = 1, binding = 0, std140) uniform Tile {
    vec4 camera; // Centre of the view in metres, then 2 * pixels per metre / width and -2 * ... / height.
    vec4 rect;   // Top-left and bottom-right corner, metres.
};
layout(location = 0) out vec2 uv;
layout(location = 1) out vec2 positionM;
void main() {
    const vec2 corners[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(1, 0), vec2(1, 1), vec2(0, 1));
    uv = corners[gl_VertexIndex];
    positionM = mix(rect.xy, rect.zw, uv);
    gl_Position = vec4((positionM - camera.xy) * camera.zw, 0, 1);
}
