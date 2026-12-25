#version 450
// The depth of the buildings set into the terrain (building.vert), in the terrain's units, into the sun's
// shadow lattice (PainterlyRenderer): the depth test keeps the nearest.
// Not that of the bars of a roof window (prkos::buildings::MeshVertex::thin): clean and at the end of a groove,
// which nothing else is.
layout(location = 3) in vec4 settledThere;
layout(location = 4) in float z;
layout(location = 0) out float depth;
void main() {
    if (settledThere.z > .5 && settledThere.w > .5) {
        discard;
    }
    depth = z;
}
