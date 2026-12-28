#version 450
// A vertex of the buildings set into the terrain (prkos::paint::BuildingVertex: prkos::buildings::extrude):
// placed in the view, and in depth as the rock is (rockCut.frag), so that the rock left in front of a building
// covers it. For its colour (building.frag) and for the shadow lattice (buildingDepth.frag).
layout(location = 0) in vec3 position; // Where it is drawn, level metres; how far behind the front, metres.
layout(location = 1) in vec4 normal;   // x right, y down, z towards the viewer; w: how open it lies to the light, below
                                       // zero on what is thin (prkos::buildings::MeshVertex); zero on a lamp cast
                                       // into the building, which is thin too and says the rest in `settled`
                                       // (fixture.glsl).
layout(location = 2) in vec4 settled;  // Minerals and sediment; the clean ceramic of a window; how far across the
                                       // groove round it (prkos::buildings::MeshVertex).
layout(set = 1, binding = 0, std140) uniform Frame {
    vec4 camera; // Centre of the view in metres, then 2 * pixels per metre / width and -2 * ... / height.
    vec4 depths; // The depth of the buildings' front and the units per metre (the terrain's); the nearest
                 // depth of the target, and one over the depths it spans.
    vec4 view;   // The view's rise; how much lower than where they lie buildings are drawn, metres.
};
layout(location = 0) out vec3 materialAt; // Where it lies before the projection (materialPosition()).
layout(location = 1) out vec2 positionM;  // Level metres, as drawn.
layout(location = 2) out vec4 facing;
layout(location = 3) out vec4 settledThere;
layout(location = 4) out float z;         // In the terrain's units.
layout(location = 5) out float thin;
void main() {
    z = depths.x + position.z * depths.y;
    gl_Position = vec4((position.xy - camera.xy) * camera.zw, clamp((z - depths.z) * depths.w, 0., 1.), 1);
    // The projection is affine, so this is exact over the triangle too.
    materialAt = vec3(position.x, position.y + view.x * position.z - view.y, position.z);
    positionM = position.xy;
    facing = vec4(normal.xyz, abs(normal.w));
    thin = normal.w <= 0. ? 1. : 0.;
    settledThere = settled;
}
