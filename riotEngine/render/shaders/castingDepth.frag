#version 450
// The depth of a casting or a room (casting.vert), in the terrain's units, into the sun's shadow lattice
// (PainterlyRenderer): the depth test keeps the nearest. Contact shadows and light rims are drawn over a
// surface, not surfaces of their own: they leave it.
layout(location = 2) in vec2 capTransition;
layout(location = 4) in float z;
layout(location = 0) out float depth;
void main() {
    if (capTransition.y < -19.5) {
        discard;
    }
    depth = z;
}
