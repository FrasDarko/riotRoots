// A lamp that is a strip (prkos::paint::Lamp::stripLengthM): it lies along x through the lamp's place, as long
// to one side as to the other. Shared by the passes that cast its shadows, each of which looks towards points
// of it instead of towards its middle.
//
// Usage: vec3 towards = toLamp + vec3(stripPoint(stripAngles(toLamp, halfM), toLamp, halfM, .5), 0., 0.);

// The directions of its two ends, `toLamp` from its middle, in the plane through the strip: radians from
// where it is nearest.
vec2 stripAngles(vec3 toLamp, float halfM) {
    float away = max(length(toLamp.yz), 1e-3);
    return atan(vec2(toLamp.x - halfM, toLamp.x + halfM) / away);
}
// How far from its middle lies the point that `share` (0 to 1) of its light passes: equal shares of the angle
// it fills send equal light.
float stripPoint(vec2 angles, vec3 toLamp, float halfM, float share) {
    float away = max(length(toLamp.yz), 1e-3);
    return clamp(away * tan(mix(angles.x, angles.y, share)) - toLamp.x, -halfM, halfM);
}
// How far its nearest point is.
float stripDistance(vec3 toLamp, float halfM) {
    float alongM = max(halfM, 0.); // below 0: a round body (lamp.glsl)
    return length(toLamp - vec3(clamp(toLamp.x, -alongM, alongM), 0., 0.));
}
