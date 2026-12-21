#version 450
// Sprites, trails' and beams' segments as quads, instanced from the frame's list (SpriteInstance in
// system.hpp, already in drawing order). One draw per run of instances that share an atlas and a target.
struct Sprite {
    vec4 placement; // position x, y (metres); size x, y (metres)
    vec4 turn;      // rotation (radians); anchor x, y (frame units); weight of frame b
    vec4 colour;    // premultiplied linear HDR; a = 0 for additive light
    vec4 cellA;     // atlas rectangle of frame a: u0, v0, u1, v1 (padding already inset)
    vec4 cellB;     // of frame b
    vec4 flags;     // 1: textured; bloom scale; 1: cut where something stands in front of the medium
};
layout(set = 0, binding = 0, std430) readonly buffer Sprites {
    Sprite sprites[];
};
layout(set = 1, binding = 0, std140) uniform Target {
    vec4 area;  // the target's rectangle of the plane: left, top, width, height (metres)
    ivec4 base; // first instance of this draw
};
layout(location = 0) out vec2 uvA;
layout(location = 1) out vec2 uvB;
layout(location = 2) out vec2 local; // 0 .. 1 over the quad
layout(location = 3) flat out vec4 colour;
layout(location = 4) flat out vec4 flags;   // textured, bloom scale, cut, weight of b
layout(location = 5) out vec2 targetUv;

void main() {
    const Sprite s = sprites[base.x + gl_InstanceIndex];
    const vec2 corner = vec2(float(gl_VertexIndex & 1), float((gl_VertexIndex >> 1) & 1));
    const vec2 offset = (corner - s.turn.yz) * s.placement.zw;
    const float c = cos(s.turn.x), sn = sin(s.turn.x);
    const vec2 p = s.placement.xy + vec2(offset.x * c - offset.y * sn, offset.x * sn + offset.y * c);
    uvA = mix(s.cellA.xy, s.cellA.zw, corner);
    uvB = mix(s.cellB.xy, s.cellB.zw, corner);
    local = corner;
    colour = s.colour;
    flags = vec4(s.flags.xyz, s.turn.w);
    targetUv = (p - area.xy) / area.zw;
    gl_Position = vec4(targetUv.x * 2.0 - 1.0, 1.0 - targetUv.y * 2.0, 0.0, 1.0); // SDL GPU: NDC y up
}
