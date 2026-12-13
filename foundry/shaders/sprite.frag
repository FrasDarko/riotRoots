#version 450
layout(location = 0) in vec4 tint;
layout(location = 1) in vec2 uv;
// SDL GPU reserves descriptor set 2 for fragment textures.
layout(set = 2, binding = 0) uniform sampler2D sprite;
layout(location = 0) out vec4 pixel;
void main() {
    pixel = texture(sprite, uv) * tint;
}
