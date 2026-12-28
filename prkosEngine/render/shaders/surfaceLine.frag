#version 450
// A line on the surfaces of buildings (surfaceLine.vert): round, lighter where it faces up and to the viewer.
layout(location = 0) in vec2 fromStart;
layout(location = 1) in float along;
layout(location = 2) flat in vec2 shape;
layout(location = 3) in float up;
layout(set = 3, binding = 0, std140) uniform Look {
    vec4 colour;
    vec4 stroke; // A pixel in metres; how long a dash is, 0: none.
};
layout(location = 0) out vec4 pixel;
void main() {
    float beyond = fromStart.x - clamp(fromStart.x, 0., shape.x);
    float off = length(vec2(beyond, fromStart.y));
    float cover = clamp(.5 + (shape.y - off) / stroke.x, 0., 1.);
    if (stroke.y > 0. && fract(along / (2. * stroke.y)) > .5) {
        discard;
    }
    if (cover <= 0.) {
        discard;
    }
    float side = clamp(fromStart.y / max(shape.y, 1e-6), -1., 1.);
    float light = .62 + .38 * sqrt(max(1. - side * side, 0.)) + .1 * up;
    pixel = vec4(min(colour.rgb * light, 1.), colour.a * cover);
}
