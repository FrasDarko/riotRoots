#version 450
// The square round a light that is seen (prkos::paint::Lamp::seen), an instance each, for lampBody.frag.
layout(set = 1, binding = 0, std140) uniform Frame {
    vec4 camera; // Centre of the view in metres, then 2 * pixels per metre / width and -2 * ... / height.
    vec4 metric; // Pixels per metre.
    vec4 bodies[192]; // Three each: where it is drawn, half its length (0: a point), the radius of its lens;
                      // its colour and strength; the depth in front of which something covers it.
};
layout(location = 0) out vec2 fromMiddle; // Metres.
layout(location = 1) out vec2 positionM;
layout(location = 2) flat out vec4 shape; // Half its length, the radius of its lens, that depth.
layout(location = 3) flat out vec4 light;
void main() {
    vec4 place = bodies[3 * gl_InstanceIndex];
    const vec2 corners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(-1, 1), vec2(1, -1), vec2(1, 1));
    // as far as its glow goes, and never less than a few pixels
    float margin = max(.46, 4. / metric.x);
    fromMiddle = corners[gl_VertexIndex] * vec2(place.z + margin, margin);
    positionM = place.xy + fromMiddle;
    shape = vec4(place.zw, bodies[3 * gl_InstanceIndex + 2].x, 0.);
    light = bodies[3 * gl_InstanceIndex + 1];
    gl_Position = vec4((positionM - camera.xy) * camera.zw, 0., 1.);
}
