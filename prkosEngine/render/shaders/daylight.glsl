// How much of the light outside reaches a place of the level (prkos/geometry/daylight.hpp): the sky's (x), the
// sun's (y), and whether day comes there at all (z; 0: it is always night). All of it without a field and
// outside it.
//
// `daylight`: the field's first node in the frame of `at`, metres, its nodes per metre, 1 when there is one;
// `nodes` across and down; `at` the place in the plane of the level.
vec3 daylightAt(sampler2D map, vec4 daylight, vec2 nodes, vec2 at) {
    if (daylight.w == 0.) {
        return vec3(1.);
    }
    vec2 node = (at - daylight.xy) * daylight.z;
    if (any(lessThan(node, vec2(0.))) || any(greaterThan(node, nodes - 1.))) {
        return vec3(1.);
    }
    return textureLod(map, (node + .5) / nodes, 0.).rgb;
}
