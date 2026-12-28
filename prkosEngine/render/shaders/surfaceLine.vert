#version 450
// A line on the surfaces of buildings (prkos/render/surfaceLines.hpp): each piece between two points as a
// rounded bar towards the viewer, placed in the view and in depth as building.vert places the buildings.
struct Point {
    vec4 at;     // In the frame of what it lies on, metres; w: how far along the line.
    vec4 normal; // The surface's; w: 1 where nothing is drawn from here to the next point.
};
layout(set = 0, binding = 0, std430) readonly buffer Points {
    Point points[];
};
layout(set = 1, binding = 0, std140) uniform Frame {
    vec4 camera; // As in building.vert.
    vec4 depths; // As in building.vert.
    vec4 view;   // The view's rise; how much lower than where they lie buildings are drawn; a pixel in metres;
                 // the line's radius.
    vec4 place;  // Where the frame of the points stands in the level; w: how much of the line is drawn, metres.
    vec4 turn;   // Its turn: cosine and sine.
};
layout(location = 0) out vec2 fromStart;     // Along the piece and across it, metres.
layout(location = 1) out float along;        // Along the whole line.
layout(location = 2) flat out vec2 shape;    // How long the piece is; the radius.
layout(location = 3) out float up;           // How much its surface faces up: it takes light from there.

// Where a point is drawn, level metres, and its depth in the terrain's units.
vec3 drawn(vec3 at, vec3 normal, float radius) {
    vec3 n = vec3(turn.x * normal.x - turn.y * normal.y, turn.y * normal.x + turn.x * normal.y, normal.z);
    vec3 p = place.xyz + vec3(turn.x * at.x - turn.y * at.y, turn.y * at.x + turn.x * at.y, at.z);
    p += n * radius; // it lies on the surface, not in it
    // Its lower half is drawn over what lies nearer on a surface that faces up: so much that is.
    float nearer = radius * (1. + max(-n.y, 0.) / view.x);
    return vec3(p.x, p.y - view.x * p.z + view.y, depths.x + (p.z - nearer) * depths.y);
}
void main() {
    int k = gl_VertexIndex / 6;
    Point a = points[k], b = points[k + 1];
    if (b.at.w > place.w && b.at.w > a.at.w) {
        float part = clamp((place.w - a.at.w) / (b.at.w - a.at.w), 0., 1.);
        b.at = mix(a.at, b.at, part);
        b.normal = mix(a.normal, b.normal, part);
    }
    if (a.at.w >= place.w || a.normal.w > .5) { // not yet, or not at all
        gl_Position = vec4(2, 2, 2, 1);
        fromStart = vec2(0);
        along = up = 0.;
        shape = vec2(0);
        return;
    }
    float radius = max(view.w, .75 * view.z);
    vec3 from = drawn(a.at.xyz, a.normal.xyz, radius), to = drawn(b.at.xyz, b.normal.xyz, radius);
    float l = distance(from.xy, to.xy);
    vec2 d = l > 1e-6 ? (to.xy - from.xy) / l : vec2(1, 0);
    const vec2 corner = vec2[](vec2(0, -1), vec2(1, -1), vec2(1, 1), vec2(0, -1), vec2(1, 1), vec2(0, 1))[gl_VertexIndex % 6];
    float reach = radius + view.z;
    fromStart = vec2(mix(-reach, l + reach, corner.x), corner.y * reach);
    vec2 p = from.xy + d * fromStart.x + vec2(-d.y, d.x) * fromStart.y;
    float share = l > 1e-6 ? clamp(fromStart.x / l, 0., 1.) : corner.x;
    float z = mix(from.z, to.z, share);
    along = mix(a.at.w, b.at.w, share);
    up = max(-mix(a.normal.y, b.normal.y, share), 0.);
    shape = vec2(l, radius);
    gl_Position = vec4((p - camera.xy) * camera.zw, clamp((z - depths.z) * depths.w, 0., 1.), 1);
}
