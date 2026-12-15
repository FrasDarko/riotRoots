// The lamp (riot::paint::Lamp), shared by every shader that lights a surface with it: rooms and rock.
// `lamp` is its position in the surface's metres, its height in front of the surface and its reach (zero
// when it is off); `lampColour` its linear colour times its strength.

// Light the lamp sends to `positionM`, and the direction towards it: by the inverse square of its
// distance, fading out at its reach.
vec3 lampLight(vec4 lamp, vec4 lampColour, vec2 positionM, out vec3 towards) {
    vec3 toLamp = vec3(lamp.xy - positionM, lamp.z);
    float d = length(toLamp);
    float window = clamp(1. - pow(d / lamp.w, 4.), 0., 1.);
    towards = toLamp / max(d, 1e-4);
    return lampColour.rgb * window * window / max(d * d, .25);
}
// Diffuse light of the lamp on a surface of normal `n` (+z towards the viewer).
vec3 lampDiffuse(vec3 albedo, vec3 n, vec3 received, vec3 towards) {
    return albedo * .85 * max(dot(n, towards), 0.) * received;
}
