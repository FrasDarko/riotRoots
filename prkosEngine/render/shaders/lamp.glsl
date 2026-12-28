// The lamps (prkos::paint::Lamp), shared by every shader that lights a surface with them: rock, buildings
// and models.
// The including shader declares among its uniforms `lampFrame`: the view's rise, one over the terrain's
// units per metre of its frame, the number of shadow channels and tile columns. Two rows per lamp in
// the frame's metres, its depth in the terrain's units and its reach; its linear colour times its strength,
// and its shadow weight. `lampCones` has a row for each: where it shines (x right, y down, z towards the
// viewer) and the cosine of half its opening, -1 for a lamp that shines all round. `lampHalves` has half the
// length of each that is a strip along x, metres; 0 for a point; below 0 for a round body, how near to it its light
// stops growing.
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
// back is drawn rise x d higher (prkos::Perspective). A strip `halfM` to either side sends the same power from
// all along it: what its points send, each by the inverse square and from its own direction, adds up to the
// sum below, whose direction is the mean one. (A surface whose plane parts the strip would take the light of
// the points in front of it alone; it takes a little less here.) A round body (`halfM` below 0) is a point from
// afar, but nearer than its size a surface sees no more of it.
vec3 incidentLight(vec2 delta, float behind, float reach, float halfM, vec3 power, out vec3 towards) {
    vec3 toLamp = vec3(delta + vec2(0., lampFrame.x * behind), -behind);
    float alongM = max(halfM, 0.);
    float d = length(toLamp - vec3(clamp(toLamp.x, -alongM, alongM), 0., 0.));
    float window = clamp(1. - pow(d / max(reach, 1e-4), 4.), 0., 1.);
    if (halfM <= 0.) {
        towards = toLamp / max(d, 1e-4);
        return power * window * window / max(d * d + halfM * halfM, .25);
    }
    vec3 a = toLamp - vec3(halfM, 0., 0.), b = toLamp + vec3(halfM, 0., 0.);
    float toA = max(length(a), 1e-4), toB = max(length(b), 1e-4);
    vec3 sum = a / toA + b / toB;
    float s = length(sum);
    towards = sum / max(s, 1e-4);
    return power * window * window * min(s / max(toA * toB + dot(a, b), 1e-6), 4.);
}
// The share of a lamp's light within its cone, soft towards the edge.
float inCone(vec4 cone, vec3 towards) {
    return cone.w <= -1. ? 1. : smoothstep(cone.w, mix(cone.w, 1., .7), dot(-towards, cone.xyz));
}
vec3 lampLight(int i, vec2 positionM, float z, out vec3 towards) {
    vec4 at = lamps[2 * i];
    vec3 received = incidentLight(at.xy - positionM, (at.z - z) * lampFrame.y, at.w, lampHalves[i],
                                  lamps[2*i+1].rgb, towards);
    return received * inCone(lampCones[i], towards);
}

// Lights outside the four shadow channels still illuminate every surface in range. `wrap` is how far light comes
// round to what faces away from it, a share of what comes straight (facingLight).
// Pixel coordinates keep this independent of the model and terrain frame origins.
float facingLight(vec3 n, vec3 towards, float wrap) {
    return max(dot(n, towards) + wrap, 0.) / (1. + wrap);
}
vec3 tiledLight(vec3 n, float z, float exponent, float wrap, out vec3 spec) {
    spec = vec3(0);
    if (lampFrame.w == 0.) return vec3(0);
    ivec2 tile = ivec2(gl_FragCoord.xy) / 128;
    vec4 header = tileData[tile.y * int(lampFrame.w) + tile.x];
    vec3 diffuse = vec3(0);
    for (uint i = floatBitsToUint(header.x); i < floatBitsToUint(header.y); i += 3) {
        vec4 at = tileData[i], sent = tileData[i+1];
        vec3 towards;
        vec3 received = incidentLight((at.xy - gl_FragCoord.xy) * header.z, (sent.w - z) * lampFrame.y,
                                      at.w, at.z, sent.rgb, towards);
        received *= inCone(tileData[i+2], towards);
        diffuse += received * facingLight(n, towards, wrap);
        if (exponent > 0.) {
            vec3 halfway = normalize(towards + vec3(0, 0, 1));
            spec += received * pow(max(dot(n, halfway), 0.), exponent);
        }
    }
    return diffuse;
}
