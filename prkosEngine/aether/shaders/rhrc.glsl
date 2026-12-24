// The records and branches of the R-HRC levels, shared by rhrcLeaves, rhrcUp, rhrcDown and rhrcResolve.
// The CPU reference is prkos/aether/transfer.hpp; the indices, branches and weights here are the same.
//
// Both records use 16 bytes. Store the two RGB triples as half floats and keep the last scalar
// (transmittance T on the way up, measure M on the way down) at full precision.
// Within a level of length m a record (block, d, y) sits at (block * (2m + 1) + d + m) * rows + y.

// Incoming light is weighted by the top measure before storage. Shift the exponent by six bits
// to keep faint contributions above the half-float floor. Undo this once in resolve.
const float rhrcIncomingScale = 64.0;

// Integer floor division and a non-negative remainder, b > 0: floorDiv and positiveMod of transfer.hpp.
// Only non-negative operands are divided (GLSL leaves % undefined for negative ones), and never through a
// float, whose quotient may land just below a whole number (GPU division is not correctly rounded).
int rhrcFloorDiv(int a, int b) {
    return a >= 0 ? a / b : -((b - 1 - a) / b);
}
int rhrcMod(int a, int b) {
    return a - b * rhrcFloorDiv(a, b);
}

uint rhrcIndex(int block, int d, int y, int m, int rows) {
    return uint((block * (2 * m + 1) + d + m) * rows + y);
}

void rhrcUnpack(uvec4 p, out vec3 l, out vec3 r, out float t) {
    const vec2 a = unpackHalf2x16(p.x), b = unpackHalf2x16(p.y), c = unpackHalf2x16(p.z);
    l = vec3(a, b.x);
    r = vec3(b.y, c);
    t = uintBitsToFloat(p.w);
}
uvec4 rhrcPack(vec3 l, vec3 r, float t) {
    return uvec4(packHalf2x16(l.rg), packHalf2x16(vec2(l.b, r.r)), packHalf2x16(r.gb), floatBitsToUint(t));
}

// The branches of a parent of length 2m and offset d: children offsets (a, b) and weights; returns how many.
int rhrcBranches(int d, int m, out ivec3 a, out ivec3 b, out vec3 w) {
    a = ivec3(0);
    b = ivec3(0);
    w = vec3(0);
    if (d == 2 * m || d == -2 * m) {
        a.x = d / 2;
        b.x = d / 2;
        w.x = 1.0;
        return 1;
    }
    if (rhrcMod(d, 2) == 1) {
        const int k = rhrcFloorDiv(d, 2);
        a.xy = ivec2(k, k + 1);
        b.xy = ivec2(k + 1, k);
        w.xy = vec2(0.5);
        return 2;
    }
    const int k = rhrcFloorDiv(d, 2);
    a = ivec3(k, k - 1, k + 1);
    b = ivec3(k, k + 1, k - 1);
    w = vec3(0.75, 0.125, 0.125);
    return 3;
}

// The measure of a line of the top level (length n, offset d): e / (2 pi n (1 + s^2)^(3/2)), s = d / n,
// with e = 1/2 on the diagonals the two orientations share.
float rhrcTopMeasure(int d, int n) {
    const float s = float(d) / float(n);
    const float e = abs(d) == n ? 0.5 : 1.0;
    return e / (6.283185307 * float(n) * pow(1.0 + s * s, 1.5));
}
