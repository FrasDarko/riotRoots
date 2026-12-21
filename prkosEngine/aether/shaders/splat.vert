#version 450
// Splats into the transfer's grid: particles' light, instant density and occlusion, and the plane's
// non-directional sources (directional ones are transferInputs.comp's: their housing). One quad per splat,
// instanced; splat.frag shades it. The CPU form is rasteriseTransfer in reference.cpp.
struct Splat {
    vec4 place;    // centre x, y (metres); radius; 1 for an opaque source (occludes its own disc fully)
    vec4 emission; // rgb: power; a: instant density at the centre
    vec4 cover;    // occlusion at the centre; unused
};
layout(set = 0, binding = 0, std430) readonly buffer Splats {
    Splat splats[];
};
layout(set = 1, binding = 0, std140) uniform Grid {
    vec4 area; // the transfer grid: left, top, width, height (metres)
    vec4 cell; // cell metres
};
layout(location = 0) out vec2 local;            // -1 .. 1 over the splat's square
layout(location = 1) flat out vec4 emission;    // power per cell of the disc
layout(location = 2) flat out vec4 extra;       // instant density, occlusion, opaque

void main() {
    const Splat s = splats[gl_InstanceIndex];
    const vec2 corner = vec2(float(gl_VertexIndex & 1), float((gl_VertexIndex >> 1) & 1)) * 2.0 - 1.0;
    // At least half a cell, as on the CPU: a smaller splat would flicker between cells.
    const float r = max(s.place.z, 0.5 * cell.x);
    const vec2 p = s.place.xy + corner * r;
    local = corner;
    // The disc covers about pi r^2 / cell^2 cells; each gets its share of the power.
    const float cells = max(3.14159265 * r * r / (cell.x * cell.x), 1.0);
    emission = vec4(s.emission.rgb / cells, 0.0);
    extra = vec4(s.emission.a, s.cover.x, s.place.w, 0.0);
    const vec2 uv = (p - area.xy) / area.zw;
    gl_Position = vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0); // SDL GPU: NDC y up
}
