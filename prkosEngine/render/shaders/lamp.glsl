// The lamps (prkos::paint::Lamp), shared by every shader that lights a surface with them: rock, buildings
// and models.
// The including shader declares among its uniforms `lampFrame`: the view's rise, one over the terrain's
// units per metre of its frame, the number of lamps; and `lamps`, two for each lamp: where it is drawn in
// the frame's metres, its depth in the terrain's units and its reach; its linear colour times its strength,
// and the model that carries it (capsules.glsl) or -1.

// A colour in the display's values that lamps may have lit above white: compressed, keeping its hue, instead of
// clipped to white.
vec3 compressed(vec3 c) {
    float m = max(max(c.r, c.g), c.b), knee = .85;
    return m > knee ? c * (knee + (1. - knee) * (1. - exp((knee - m) / (1. - knee)))) / m : c;
}
// Light lamp `i` sends to a surface drawn at `positionM`, `z` deep, and the direction towards it (+z towards
// the viewer): by the inverse square of its distance, fading out at its reach. A point d metres further
// back is drawn rise x d higher (prkos::Perspective).
vec3 lampLight(int i, vec2 positionM, float z, out vec3 towards) {
    vec4 at = lamps[2 * i];
    float behind = (at.z - z) * lampFrame.y;
    vec3 toLamp = vec3(at.xy - positionM + vec2(0., lampFrame.x * behind), -behind);
    float d = length(toLamp);
    float window = clamp(1. - pow(d / max(at.w, 1e-4), 4.), 0., 1.);
    towards = toLamp / max(d, 1e-4);
    return lamps[2 * i + 1].rgb * window * window / max(d * d, .25);
}
