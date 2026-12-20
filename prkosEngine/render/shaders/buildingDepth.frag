#version 450
// The depth of the buildings set into the terrain (building.vert), in the terrain's units, into the sun's
// shadow lattice (PainterlyRenderer): the depth test keeps the nearest.
layout(location = 4) in float z;
layout(location = 0) out float depth;
void main() {
    depth = z;
}
