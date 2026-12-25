#version 450
// Sprites and the segments of trails and beams as quads, instanced from the frame's list (SpriteInstance
// and Ribbon in system.hpp, already in drawing order). One draw per run of instances that share an atlas
// and a target. A sprite is placed by its position, size, rotation and anchor; a ribbon's segment (flags.x
// 2) covers its line and its soft edge, and sprite.frag measures each pixel's distance to it.
struct Sprite {
    vec4 placement; // sprite: position x, y (metres); size x, y. Segment: its ends a x, y and b x, y
    vec4 turn;      // sprite: rotation (radians); anchor x, y (frame units); weight of frame b.
                    // Segment: half width, the soft edge (metres), fade at a and at b
    vec4 colour;    // premultiplied linear HDR; a = 0 for additive light
    vec4 cellA;     // sprite: atlas rectangle of frame a: u0, v0, u1, v1 (padding inset). Segment: 1 when
                    // the line ends round at a, at b; its softness
    vec4 cellB;     // of frame b. Segment: the normals of the lines that part it from its neighbours at a, at b
    vec4 flags;     // 1: textured, 2: a ribbon's segment, else a soft dot; bloom scale; 1: cut where
                    // something stands in front of the medium
};
layout(set = 0, binding = 0, std430) readonly buffer Sprites {
    Sprite sprites[];
};
layout(set = 1, binding = 0, std140) uniform Target {
    vec4 area;  // the target's rectangle of the plane: left, top, width, height (metres)
    ivec4 base; // first instance of this draw
};
layout(location = 0) out vec2 uvA;   // segment: the plane point
layout(location = 1) out vec2 uvB;
layout(location = 2) out vec2 local; // 0 .. 1 over the quad
layout(location = 3) flat out vec4 colour;
layout(location = 4) flat out vec4 flags; // kind, bloom scale, cut, weight of b
layout(location = 5) out vec2 targetUv;
layout(location = 6) flat out int index;
layout(location = 7) flat out int boundary;
layout(location = 8) out vec2 planePoint;

void main() {
    index = base.x + gl_InstanceIndex;
    const Sprite s = sprites[index];
    const vec2 corner = vec2(float(gl_VertexIndex & 1), float((gl_VertexIndex >> 1) & 1));
    vec2 p;
    if (s.flags.x > 1.5) {
        const vec2 a = s.placement.xy, b = s.placement.zw;
        const float len = length(b - a);
        const vec2 along = len > 0.0 ? (b - a) / len : vec2(1, 0);
        const vec2 across = vec2(-along.y, along.x);
        const float reach = s.turn.x + s.turn.y;
        const vec2 q = mix(vec2(-reach, -reach), vec2(len + reach, reach), corner);
        p = a + along * q.x + across * q.y;
        uvA = p;
        uvB = vec2(0);
    } else {
        const vec2 offset = (corner - s.turn.yz) * s.placement.zw;
        const float c = cos(s.turn.x), sn = sin(s.turn.x);
        p = s.placement.xy + vec2(offset.x * c - offset.y * sn, offset.x * sn + offset.y * c);
        uvA = mix(s.cellA.xy, s.cellA.zw, corner);
        uvB = mix(s.cellB.xy, s.cellB.zw, corner);
    }
    local = corner;
    planePoint = p;
    boundary = int(s.flags.w);
    colour = s.colour;
    flags = vec4(s.flags.xyz, s.turn.w);
    targetUv = (p - area.xy) / area.zw;
    gl_Position = vec4(targetUv.x * 2.0 - 1.0, 1.0 - targetUv.y * 2.0, 0.0, 1.0); // SDL GPU: NDC y up
}
