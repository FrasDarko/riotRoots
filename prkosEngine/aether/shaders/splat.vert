#version 450
// Splats into the transfer's grid: particles' light, instant density and occlusion, and the plane's
// non-directional sources (directional ones are transferInputs.comp's: their housing). One quad per splat,
// instanced, over the splat's shape and one cell beyond it (the reach of the bilinear deposit); splat.frag
// shades it. The CPU form is rasteriseTransfer in reference.cpp.
struct Splat {
    vec4 place;    // centre x, y (disc and box centre, a segment's first end); radius; kind (0 disc, 1 box,
                   // 2 segment)
    vec4 shape;    // box: half size x, y; segment: second end x, y; points the light is spread over; 1 when
                   // the source is opaque
    vec4 emission; // rgb: power; a: instant density at the centre
    vec4 cover;    // occlusion at the centre; radius of the density's and occlusion's falloff (0: none);
                   // box: points across x and y
};
layout(set = 0, binding = 0, std430) readonly buffer Splats {
    Splat splats[];
};
layout(set = 1, binding = 0, std140) uniform Grid {
    vec4 area; // the transfer grid: left, top, width, height (metres)
    vec4 cell; // cell metres
};
layout(location = 0) flat out int index; // the splat, for splat.frag

void main() {
    const Splat s = splats[gl_InstanceIndex];
    const vec2 corner = vec2(float(gl_VertexIndex & 1), float((gl_VertexIndex >> 1) & 1));
    vec2 lo, hi;
    const int kind = int(s.place.w + 0.5);
    if (kind == 1) {
        lo = s.place.xy - s.shape.xy;
        hi = s.place.xy + s.shape.xy;
    } else if (kind == 2) {
        lo = min(s.place.xy, s.shape.xy) - vec2(s.place.z);
        hi = max(s.place.xy, s.shape.xy) + vec2(s.place.z);
    } else {
        lo = s.place.xy - vec2(s.place.z);
        hi = s.place.xy + vec2(s.place.z);
    }
    lo = min(lo, s.place.xy - vec2(s.cover.y)) - vec2(cell.x);
    hi = max(hi, s.place.xy + vec2(s.cover.y)) + vec2(cell.x);
    const vec2 p = mix(lo, hi, corner);
    index = gl_InstanceIndex;
    const vec2 uv = (p - area.xy) / area.zw;
    gl_Position = vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0); // SDL GPU: NDC y up
}
