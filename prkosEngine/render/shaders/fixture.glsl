// Lamps cast into the buildings (prkos::buildings::Stuff::Metal and Glass), for building.frag: what the vertices
// of one say about it and what it is made of. Their colours and how strongly they burn stand in a table with
// four rows for each (prkos::paint::FixtureLook), so that a change of these uploads no triangles.
layout(set = 2, binding = FIXTURE_BINDING, std430) readonly buffer Fixtures {
    vec4 fixtureRows[];
};
struct Fixture {
    bool glass;
    float open;      // How much of the level's light gets there.
    vec3 own;        // Its colour, as displayed.
    vec3 light;      // The colour of the light it gives, linear.
    float burning;   // 0 to 1; 0 for the metal.
    float metallic;
    float exponent;  // Of its highlights.
    float shine;     // How strong they are.
    float rim;       // How bright the edge of the glass is.
};
// `settledThere` of a vertex whose `facing.w` is 0 (buildingVertices.cpp): how open it lies; twice the high part
// of its number and one more for glass; one; the low part.
Fixture fixtureOf(vec4 said) {
    ivec4 bytes = ivec4(said * 255. + .5);
    int row = 4 * ((bytes.y >> 1) * 256 + bytes.w);
    Fixture f;
    f.glass = (bytes.y & 1) == 1;
    f.open = said.x;
    vec4 surface = fixtureRows[row + (f.glass ? 1 : 0)], light = fixtureRows[row + 2], rest = fixtureRows[row + 3];
    float rough = clamp(surface.w, .05, 1.);
    f.own = surface.rgb;
    f.light = light.rgb;
    f.burning = f.glass ? rest.y : 0.;
    f.metallic = f.glass ? 0. : rest.x;
    f.exponent = clamp(2. / (rough * rough * rough * rough) - 2., 2., 180.);
    f.shine = (1. - rough) * (f.glass ? .55 : mix(.35, 1.1, f.metallic));
    f.rim = f.glass ? light.w : 0.;
    return f;
}
// What a surface that reflects sees of the room: darker below, brighter above, as smooth as it is rough.
float roomSeen(vec3 n, float smoothness) {
    vec3 r = reflect(vec3(0, 0, -1), n);
    return mix(1., mix(.45, 1.45, smoothstep(-.7, .7, -r.y)), smoothness);
}
// The glass itself while it burns, linear: whitest where one looks through most of it.
vec3 glow(Fixture f, vec3 n) {
    float through = clamp(n.z, 0., 1.);
    return mix(f.light, vec3(1), .6 * f.burning * through * through * through) * f.burning *
           mix(.3, 1.3, through * through);
}
