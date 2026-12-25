// The lamps (prkos::paint::Lamp), shared by every shader that lights a surface with them: rock, buildings
// and models.
// The including shader declares among its uniforms `lampFrame`: the view's rise, one over the terrain's
// units per metre of its frame, the number of shadow channels and tile columns. Two rows per lamp in
// the frame's metres, its depth in the terrain's units and its reach; its linear colour times its strength,
// and its shadow weight. `lampCones` has a row for each: where it shines (x right, y down, z towards the
// viewer) and the cosine of half its opening, -1 for a lamp that shines all round.
layout(set = 2, binding = LAMP_BINDING, std430) readonly buffer LampTiles {
    vec4 tileData[];
};

// A colour in the display's values that lamps may have lit above white: compressed, keeping its hue, instead of
// clipped to white.
vec3 compressed(vec3 c) {
    float m = max(max(c.r, c.g), c.b), knee = .85;
    return m > knee ? c * (knee + (1. - knee) * (1. - exp((knee - m) / (1. - knee)))) / m : c;
}
// Light lamp `i` sends to a surface drawn at `positionM`, `z` deep, and the direction towards it (+z towards
// the viewer): by the inverse square of its distance, fading out at its reach. A point d metres further
// back is drawn rise x d higher (prkos::Perspective).
vec3 incidentLight(vec2 delta, float behind, float reach, vec3 power, out vec3 towards) {
    vec3 toLamp = vec3(delta + vec2(0., lampFrame.x * behind), -behind);
    float d = length(toLamp);
    float window = clamp(1. - pow(d / max(reach, 1e-4), 4.), 0., 1.);
    towards = toLamp / max(d, 1e-4);
    return power * window * window / max(d * d, .25);
}
// The share of a lamp's light within its cone, soft towards the edge.
float inCone(vec4 cone, vec3 towards) {
    return cone.w <= -1. ? 1. : smoothstep(cone.w, mix(cone.w, 1., .7), dot(-towards, cone.xyz));
}
vec3 lampLight(int i, vec2 positionM, float z, out vec3 towards) {
    vec4 at = lamps[2 * i];
    vec3 received = incidentLight(at.xy - positionM, (at.z - z) * lampFrame.y, at.w, lamps[2*i+1].rgb, towards);
    return received * inCone(lampCones[i], towards);
}

// Lights outside the four shadow channels still illuminate every surface in range.
// Pixel coordinates keep this independent of the model and terrain frame origins.
vec3 tiledLight(vec3 n, float z, float exponent, out vec3 spec) {
    spec = vec3(0);
    if (lampFrame.w == 0.) return vec3(0);
    ivec2 tile = ivec2(gl_FragCoord.xy) / 128;
    vec4 header = tileData[tile.y * int(lampFrame.w) + tile.x];
    float behind = (header.w - z) * lampFrame.y;
    vec3 diffuse = vec3(0);
    for (uint i = floatBitsToUint(header.x); i < floatBitsToUint(header.y); i += 3) {
        vec4 at = tileData[i];
        vec3 towards;
        vec3 received = incidentLight((at.xy - gl_FragCoord.xy) * header.z, behind,
                                      at.w, tileData[i+1].rgb, towards);
        received *= inCone(tileData[i+2], towards);
        diffuse += received * max(dot(n, towards), 0.);
        if (exponent > 0.) {
            vec3 halfway = normalize(towards + vec3(0, 0, 1));
            spec += received * pow(max(dot(n, halfway), 0.), exponent);
        }
    }
    return diffuse;
}
