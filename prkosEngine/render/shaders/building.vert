#version 450
// A vertex of the buildings set into the terrain (prkos::paint::BuildingVertex: prkos::buildings::extrude,
// coloured as drawn): placed in the view, and in depth as the rock is (rockCut.frag), so that the rock left in
// front of a building covers it.
layout(location = 0) in vec3 position; // Where it is drawn, level metres; how far behind the front, metres.
layout(location = 1) in vec4 colour;
layout(set = 1, binding = 0, std140) uniform Frame {
    vec4 camera; // Centre of the view in metres, then 2 * pixels per metre / width and -2 * ... / height.
    vec4 depths; // The depth of the buildings' front and the units per metre (the terrain's); the nearest
                 // depth of the target, and one over the depths it spans.
};
layout(location = 0) out vec4 shade;
void main() {
    float z = depths.x + position.z * depths.y;
    gl_Position = vec4((position.xy - camera.xy) * camera.zw, clamp((z - depths.z) * depths.w, 0., 1.), 1);
    shade = colour;
}
