#version 450
layout(location = 0) out vec4 pixel;
void main() {
    // Writes are disabled during parity. The same module supplies the untextured inspection pass.
    pixel = vec4(.65, .65, .65, 1.);
}
