#version 450
// A vertex of the buildings set into the terrain (prkos::paint::BuildingVertex: prkos::buildings::extrude,
// coloured as drawn): placed in the view, and in depth as the rock is (rockCut.frag), so that the rock left in
// front of a building covers it. For its colour (building.frag) and for the shadow lattice (buildingDepth.frag).
layout(location = 0) in vec3 position; // Where it is drawn, level metres; how far behind the front, metres.
layout(location = 1) in vec4 colour;   // In full sun; alpha: the share of it that is the sun's.
layout(location = 2) in vec4 normal;   // x right, y down, z towards the viewer; w: how brightly it is lit.
layout(set = 1, binding = 0, std140) uniform Frame {
    vec4 camera; // Centre of the view in metres, then 2 * pixels per metre / width and -2 * ... / height.
    vec4 depths; // The depth of the buildings' front and the units per metre (the terrain's); the nearest
                 // depth of the target, and one over the depths it spans.
};
layout(location = 0) out vec4 shade;
layout(location = 1) out vec2 positionM; // Level metres.
layout(location = 2) out vec4 facing;
layout(location = 4) out float z;        // In the terrain's units.
void main() {
    z = depths.x + position.z * depths.y;
    gl_Position = vec4((position.xy - camera.xy) * camera.zw, clamp((z - depths.z) * depths.w, 0., 1.), 1);
    shade = colour;
    positionM = position.xy;
    facing = normal;
}
