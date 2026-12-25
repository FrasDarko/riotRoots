#ifndef LATTICE_DEPTH
#define LATTICE_DEPTH
// What a texel of the shadow lattice holds (prkos::paint::PainterlyRenderer): EMPTY or more where nothing is,
// else the nearest depth in the terrain's units. What lies there is solid all the way back from it, but for
// what is thin, marked by THIN added to its depth: solid for THICKNESS behind it, a quarter of a metre.
const float EMPTY = 1e29;
const float THIN = 65536.;
const float THICKNESS = 6.;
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
#endif
