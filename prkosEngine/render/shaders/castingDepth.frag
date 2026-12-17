#version 450
// The depth of a casting or a room (casting.vert), in the terrain's units, into the sun's shadow lattice
// (PainterlyRenderer): the depth test keeps the nearest. Light rims are drawn over a surface, not surfaces of
// their own: they leave it. Compiled with CUT (castingCut.frag) it clears the lattice within a room's parity
// mask instead, as far as its clear value: the rock a room is dug into is not there to cast shadows.
layout(location = 2) in vec2 capTransition;
layout(location = 4) in float z;
layout(location = 0) out float depth;
void main() {
#ifdef CUT
    depth = 1e30;
    gl_FragDepth = 1.;
#else
    if (capTransition.y < -29.5) {
        discard;
    }
    depth = z;
#endif
}
