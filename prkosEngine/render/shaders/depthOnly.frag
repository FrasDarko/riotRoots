#version 450
// Nothing: the depth of what is drawn is all that is wanted (surfaceLinePass.hpp).
layout(location = 0) out vec4 pixel;
void main() {
    pixel = vec4(0);
}
