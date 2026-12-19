#version 450
// A triangle of the buildings set into the terrain (building.vert), in the colour it was lit with.
layout(location = 0) in vec4 shade;
layout(location = 0) out vec4 pixel;
void main() {
    pixel = vec4(shade.rgb, 1);
}
