#ifndef LATTICE_DEPTH
#define LATTICE_DEPTH
// What a texel of the shadow lattice holds (prkos::paint::PainterlyRenderer): EMPTY or more where nothing is,
// else the nearest depth in the terrain's units. What lies there is solid all the way back from it, but for
// what is thin, marked by THIN added to its depth: solid for THICKNESS behind it, a quarter of a metre.
const float EMPTY = 1e29;
const float THIN = 65536.;
const float THICKNESS = 6.;
// The shadow of what is thin fades out over so much of its depth, half of it to either side of THICKNESS. A
// roof runs back by half a unit or more from one texel to the next, and where a window's edge steps to the
// next row of texels, a sharp end of its shadow would jump by many: teeth along it.
const float FADE = 8.;
bool isThin(float held) {
    return held > .5 * THIN && held < EMPTY;
}
float depthOf(float held) {
    return isThin(held) ? held - THIN : held;
}
// Whether a ray `z` deep there lies in what a texel holds.
bool reaches(float held, float z) {
    float behind = z - depthOf(held);
    return behind >= 0. && (!isThin(held) || behind < THICKNESS);
}
// The same for a ray on its way to a light, which what lies less than `bias` in front of it does not stop.
bool stops(float held, float z, float bias) {
    float behind = z - depthOf(held);
    return behind > bias && (!isThin(held) || behind < THICKNESS + bias);
}
// How much of its light, 0 to 1, such a ray loses there.
float stopped(float held, float z, float bias) {
    float behind = z - depthOf(held) - bias;
    return behind <= 0. ? 0. : isThin(held) ? clamp((THICKNESS - behind) / FADE + .5, 0., 1.) : 1.;
}
#endif
