#version 450
// The depth of a terrain tile painted as its surface (prkos::terrain::paint::Surface), in the scene's units,
// where the rock covers the texel: into the sun's shadow lattice (PainterlyRenderer), whose depth test keeps
// the nearest of rock and rooms. Drawn with terrain.vert over the lattice; where nothing covers a texel it
// keeps the clear value, far away.
layout(location = 0) in vec2 uv;
layout(location = 0) out float depth;
layout(set = 2, binding = 0) uniform sampler2D geometry; // Sampled nearest: the depth is in z.
layout(set = 2, binding = 1) uniform sampler2D lighting; // Coverage in alpha.
layout(set = 3, binding = 0, std140) uniform Tile {
    // x: the depth of the surface's zero (Shading::zMin); y: the lattice's nearest depth, z: one over the
    // depths it spans.
    vec4 zero;
};
void main() {
    if (texture(lighting, uv).a < .5) {
        discard;
    }
    depth = texture(geometry, uv).z * (65535. / 16.) + zero.x;
    gl_FragDepth = clamp((depth - zero.y) * zero.z, 0., 1.);
}
