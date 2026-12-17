// The elementary functions of fdlibm (see fdlibm.hpp for why the terrain module carries its own).
//
// This file is derived from FreeBSD msun (lib/msun/src) in the form in which Mozilla ships it with
// SpiderMonkey (modules/fdlibm/src): k_sin, k_cos, k_tan, e_rem_pio2, k_rem_pio2, s_sin, s_cos,
// s_tan, s_atan, e_atan2, e_exp, e_hypot, e_log2 and k_log.h. Every one of those files carries the
// following notice, which applies to the code below:
//
// ====================================================
// Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
// Copyright (C) 2004 by Sun Microsystems, Inc. All rights reserved.
//
// Developed at SunSoft, a Sun Microsystems, Inc. business.
// Permission to use, copy, modify, and distribute this
// software is freely granted, provided that this notice
// is preserved.
// ====================================================
//
// (k_tan, e_exp: 2004; all others: 1993. e_rem_pio2 was optimized by Bruce D. Evans.)
//
// Changes made for this module: one C++ translation unit; the bits of a double are read and written
// with std::bit_cast instead of the EXTRACT_WORDS family of macros; the single-precision, extended
// and quad branches are removed; code whose only purpose was to raise a floating-point exception
// flag (`if (huge + x > one)`) is reduced to its result; `goto` became structured control flow. The
// arithmetic is untouched: the constants, the operations and their order are the original ones,
// and so are the names of the variables, so that this file can be compared with its source line by
// line. The results are identical to SpiderMonkey's in every bit; prkosEngine/tests/terrain/
// mathTests.cpp holds it to that.
#include "fdlibm.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

namespace prkos::terrain::fdlibm {
namespace {
using std::int32_t;
using std::uint32_t;
using std::uint64_t;

constexpr double infinity = std::numeric_limits<double>::infinity();

// ---------------------------------------------------------------- the two 32-bit halves of a double
// fdlibm reads a double as a "high word" (sign, 11 exponent bits, top 20 mantissa bits) and a "low
// word" (the other 32 mantissa bits), and compares the high word as a signed integer.

int32_t highWord(double x) {
    return static_cast<int32_t>(static_cast<uint32_t>(std::bit_cast<uint64_t>(x) >> 32));
}
uint32_t lowWord(double x) {
    return static_cast<uint32_t>(std::bit_cast<uint64_t>(x));
}
double fromWords(int32_t high, uint32_t low) {
    return std::bit_cast<double>((uint64_t{static_cast<uint32_t>(high)} << 32) | low);
}
/// `x` with its high word replaced (SET_HIGH_WORD).
double withHighWord(double x, int32_t high) {
    return fromWords(high, lowWord(x));
}
/// `x` with its low word replaced (SET_LOW_WORD).
double withLowWord(double x, uint32_t low) {
    return fromWords(highWord(x), low);
}
/// 2^n for -1022 <= n <= 1023. Multiplying by it is what `scalbn` does wherever this file needs it:
/// the products stay in the normal range, so they are exact.
double twoToThe(int n) {
    return fromWords((0x3ff + n) << 20, 0);
}

// ---------------------------------------------------------------- k_sin.c
// kernelSin(x, y, iy): sine on ~[-pi/4, pi/4]. `y` is the tail of `x` (the argument is x + y);
// `iy` = 0 says that y is 0.
//
//  1. sin(-x) = -sin(x), so only positive x matters.
//  2. sin(x) is approximated by a polynomial of degree 13 on [0, pi/4]:
//         sin(x) ~ x + S1*x^3 + ... + S6*x^13,   error of sin(x)/x below 2^-58.
//  3. sin(x + y) = sin(x) + sin'(x')*y ~ sin(x) + (1 - x*x/2)*y. For better accuracy, with
//         r = x^3 * (S2 + x^2*(S3 + x^2*(S4 + x^2*(S5 + x^2*S6))))
//     the result is  x + (S1*x^3 + (x^2*(r - y/2) + y)).
constexpr double S1 = -1.66666666666666324348e-01; /* 0xBFC55555, 0x55555549 */
constexpr double S2 = 8.33333333332248946124e-03;  /* 0x3F811111, 0x1110F8A6 */
constexpr double S3 = -1.98412698298579493134e-04; /* 0xBF2A01A0, 0x19C161D5 */
constexpr double S4 = 2.75573137070700676789e-06;  /* 0x3EC71DE3, 0x57B1FE7D */
constexpr double S5 = -2.50507602534068634195e-08; /* 0xBE5AE5E6, 0x8A2B9CEB */
constexpr double S6 = 1.58969099521155010221e-10;  /* 0x3DE5D93A, 0x5ACFD57C */

double kernelSin(double x, double y, int iy) {
    const double z = x * x;
    const double w = z * z;
    const double r = S2 + z * (S3 + z * S4) + z * w * (S5 + z * S6);
    const double v = z * x;
    if (iy == 0) {
        return x + v * (S1 + z * r);
    }
    return x - ((z * (0.5 * y - v * r) - y) - v * S1);
}

// ---------------------------------------------------------------- k_cos.c
// kernelCos(x, y): cosine on [-pi/4, pi/4], `y` is the tail of `x`.
//
//  1. cos(x) is approximated by a polynomial of degree 14 on [0, pi/4]:
//         cos(x) ~ 1 - x*x/2 + C1*x^4 + ... + C6*x^14,   error below 2^-58.
//  2. With r = C1*x^4 + ... + C6*x^14, and since cos(x + y) ~ cos(x) - x*y,
//         cos(x + y) = 1 - (x*x/2 - (r - x*y)).
//     For better accuracy this is rearranged to  w + (tmp + (r - x*y))  where w = 1 - x*x/2 and
//     tmp is the tiny correction that makes 1 - x*x/2 == w + tmp exact.
constexpr double C1 = 4.16666666666666019037e-02;  /* 0x3FA55555, 0x5555554C */
constexpr double C2 = -1.38888888888741095749e-03; /* 0xBF56C16C, 0x16C15177 */
constexpr double C3 = 2.48015872894767294178e-05;  /* 0x3EFA01A0, 0x19CB1590 */
constexpr double C4 = -2.75573143513906633035e-07; /* 0xBE927E4F, 0x809C52AD */
constexpr double C5 = 2.08757232129817482790e-09;  /* 0x3E21EE9E, 0xBDB4B1C4 */
constexpr double C6 = -1.13596475577881948265e-11; /* 0xBDA8FAE9, 0xBE8838D4 */

double kernelCos(double x, double y) {
    const double z = x * x;
    double w = z * z;
    const double r = z * (C1 + z * (C2 + z * C3)) + w * w * (C4 + z * (C5 + z * C6));
    const double hz = 0.5 * z;
    w = 1.0 - hz;
    return w + (((1.0 - w) - hz) + (z * r - x * y));
}

// ---------------------------------------------------------------- k_tan.c
// kernelTan(x, y, iy): tangent on ~[-pi/4, pi/4], `y` is the tail of `x`. Returns tan(x + y) for
// iy = 1 and -1/tan(x + y) for iy = -1.
//
//  1. tan(-x) = -tan(x), so only positive x matters.
//  2. tan(x) is approximated by an odd polynomial of degree 27 on [0, 0.67434]:
//         tan(x) ~ x + T1*x^3 + ... + T13*x^27,   error of tan(x)/x below 2^-59.2.
//     Since tan(x + y) ~ tan(x) + (1 + x*x)*y, with
//         r = x^3 * (T2 + x^2*(T3 + x^2*(... + x^2*(T12 + x^2*T13))))
//     the result is  x + (T1*x^3 + (x^2*(r + y) + y)).
//  3. For x in [0.67434, pi/4], let y = pi/4 - x; then
//         tan(x) = tan(pi/4 - y) = (1 - tan(y)) / (1 + tan(y))
//                = 1 - 2*(tan(y) - tan(y)^2 / (1 + tan(y))).
constexpr double T[] = {
    3.33333333333334091986e-01,  /* 3FD55555, 55555563 */
    1.33333333333201242699e-01,  /* 3FC11111, 1110FE7A */
    5.39682539762260521377e-02,  /* 3FABA1BA, 1BB341FE */
    2.18694882948595424599e-02,  /* 3F9664F4, 8406D637 */
    8.86323982359930005737e-03,  /* 3F8226E3, E96E8493 */
    3.59207910759131235356e-03,  /* 3F6D6D22, C9560328 */
    1.45620945432529025516e-03,  /* 3F57DBC8, FEE08315 */
    5.88041240820264096874e-04,  /* 3F4344D8, F2F26501 */
    2.46463134818469906812e-04,  /* 3F3026F7, 1A8D1068 */
    7.81794442939557092300e-05,  /* 3F147E88, A03792A6 */
    7.14072491382608190305e-05,  /* 3F12B80F, 32F0A7E9 */
    -1.85586374855275456654e-05, /* BEF375CB, DB605373 */
    2.59073051863633712884e-05,  /* 3EFB2A70, 74BF7AD4 */
};
constexpr double pio4 = 7.85398163397448278999e-01;   /* 3FE921FB, 54442D18 */
constexpr double pio4lo = 3.06161699786838301793e-17; /* 3C81A626, 33145C07 */

double kernelTan(double x, double y, int iy) {
    double z, r, v, w, s;
    const int32_t hx = highWord(x);
    const int32_t ix = hx & 0x7fffffff; /* high word of |x| */
    if (ix >= 0x3FE59428) {             /* |x| >= 0.6744 */
        if (hx < 0) {
            x = -x;
            y = -y;
        }
        z = pio4 - x;
        w = pio4lo - y;
        x = z + w;
        y = 0.0;
    }
    z = x * x;
    w = z * z;
    // Break x^5*(T[1] + x^2*T[2] + ...) into
    //   x^5*(T[1] + x^4*T[3] + ... + x^20*T[11]) + x^5*(x^2*(T[2] + x^4*T[4] + ... + x^22*T[12]))
    r = T[1] + w * (T[3] + w * (T[5] + w * (T[7] + w * (T[9] + w * T[11]))));
    v = z * (T[2] + w * (T[4] + w * (T[6] + w * (T[8] + w * (T[10] + w * T[12])))));
    s = z * x;
    r = y + z * (s * (r + v) + y);
    r += T[0] * s;
    w = x + r;
    if (ix >= 0x3FE59428) {
        v = static_cast<double>(iy);
        return (hx < 0 ? -1.0 : 1.0) * (v - 2.0 * (x - (w * w / (w + v) - r)));
    }
    if (iy == 1) {
        return w;
    }
    // Compute -1.0 / (x + r) accurately (plain -1.0 / (x + r) would be off by up to 2 ulp).
    z = withLowWord(w, 0);
    v = r - (z - x);           /* z + v = r + x */
    const double a = -1.0 / w; /* a = -1.0 / w */
    const double t = withLowWord(a, 0);
    s = 1.0 + t * z;
    return t + a * (s + t * v);
}

// ---------------------------------------------------------------- k_rem_pio2.c
// kernelRemPio2(x, y, e0, nx): the remainder of a huge argument modulo pi/2, in double precision.
// Returns the last three bits of N and writes y[0] + y[1] = x - N*pi/2 with |y| < pi/4.
//
// The method computes the integer (mod 8) and the fraction of (2/pi)*x without doing the full
// multiplication: the part of the product that is known to be a huge integer (= 0 mod 8) is
// skipped, so the number of operations does not depend on the exponent of the input.
//
//   x[]    the input, positive, broken into nx pieces of 24 bits held in doubles; x[0]*2^e0 are the
//          top 24 bits. For a double z:  e0 = ilogb(z) - 23, z = scalbn(z, -e0), then three times
//          x[i] = floor(z), z = (z - x[i]) * 2^24.
//   jk     jk + 1 terms of ipio2[] are used at first (4 is the recommended value for doubles; two
//          more than one would expect, so that the recomputation test works).
//   jz     the number of terms of ipio2[] used so far.
//   jv     the first term of ipio2[] that matters:  jv = max(0, (e0 - 3) / 24).
//   q[]    the product of x and 2/pi in 24-bit chunks held in doubles, q0 the exponent of q[0].
//   f[]    ipio2[] in floating point;  iq[]  q[] as integers;  fq[]  the final product x*(2/pi)*(pi/2).
//   ih     > 0 says that the fraction is >= 0.5, so the result is negative (the nearest N is used).

// 2/pi in 24-bit chunks: ipio2[i] * 2^(-24*(i + 1)) is the i-th chunk after the binary point. These
// 66 terms are enough for every double (the largest e0 is 1000).
constexpr int32_t ipio2[] = {
    0xA2F983, 0x6E4E44, 0x1529FC, 0x2757D1, 0xF534DD, 0xC0DB62, 0x95993C, 0x439041, 0xFE5163, 0xABDEBB,
    0xC561B7, 0x246E3A, 0x424DD2, 0xE00649, 0x2EEA09, 0xD1921C, 0xFE1DEB, 0x1CB129, 0xA73EE8, 0x8235F5,
    0x2EBB44, 0x84E99C, 0x7026B4, 0x5F7E41, 0x3991D6, 0x398353, 0x39F49C, 0x845F8B, 0xBDF928, 0x3B1FF8,
    0x97FFDE, 0x05980F, 0xEF2F11, 0x8B5A0A, 0x6D1F6D, 0x367ECF, 0x27CB09, 0xB74F46, 0x3F669E, 0x5FEA2D,
    0x7527BA, 0xC7EBE5, 0xF17B3D, 0x0739F7, 0x8A5292, 0xEA6BFB, 0x5FB11F, 0x8D5D08, 0x560330, 0x46FC7B,
    0x6BABF0, 0xCFBC20, 0x9AF436, 0x1DA9E3, 0x91615E, 0xE61B08, 0x659985, 0x5F14A0, 0x68408D, 0xFFD880,
    0x4D7327, 0x310606, 0x1556CA, 0x73A8C9, 0x60E27B, 0xC08C6B,
};
// pi/2 cut into 24-bit chunks.
constexpr double PIo2[] = {
    1.57079625129699707031e+00, /* 0x3FF921FB, 0x40000000 */
    7.54978941586159635335e-08, /* 0x3E74442D, 0x00000000 */
    5.39030252995776476554e-15, /* 0x3CF84698, 0x80000000 */
    3.28200341580791294123e-22, /* 0x3B78CC51, 0x60000000 */
    1.27065575308067607349e-29, /* 0x39F01B83, 0x80000000 */
    1.22933308981111328932e-36, /* 0x387A2520, 0x40000000 */
    2.73370053816464559624e-44, /* 0x36E38222, 0x80000000 */
    2.16741683877804819444e-51, /* 0x3569F31D, 0x00000000 */
};
constexpr double two24 = 1.67772160000000000000e+07;  /* 0x41700000, 0x00000000 */
constexpr double twon24 = 5.96046447753906250000e-08; /* 0x3E700000, 0x00000000 */

int kernelRemPio2(const double* x, double* y, int e0, int nx) {
    constexpr int32_t jk = 4; /* double precision */
    constexpr int32_t jp = jk;
    int32_t jz, carry, n, iq[20] = {}, i, j, k, q0, ih;
    double z, fw, f[20] = {}, fq[20] = {}, q[20] = {};

    /* determine jx, jv, q0; note that 3 > q0 */
    const int32_t jx = nx - 1;
    int32_t jv = (e0 - 3) / 24;
    if (jv < 0) {
        jv = 0;
    }
    q0 = e0 - 24 * (jv + 1);

    /* set up f[0] to f[jx+jk] where f[jx+jk] = ipio2[jv+jk] */
    j = jv - jx;
    const int32_t m = jx + jk;
    for (i = 0; i <= m; i++, j++) {
        f[i] = (j < 0) ? 0.0 : static_cast<double>(ipio2[j]);
    }

    /* compute q[0], q[1], ... q[jk] */
    for (i = 0; i <= jk; i++) {
        for (j = 0, fw = 0.0; j <= jx; j++) {
            fw += x[j] * f[jx + i - j];
        }
        q[i] = fw;
    }

    jz = jk;
    while (true) {
        /* distill q[] into iq[] reversingly */
        for (i = 0, j = jz, z = q[jz]; j > 0; i++, j--) {
            fw = static_cast<double>(static_cast<int32_t>(twon24 * z));
            iq[i] = static_cast<int32_t>(z - two24 * fw);
            z = q[j - 1] + fw;
        }

        /* compute n */
        z = z * twoToThe(q0);             /* actual value of z */
        z -= 8.0 * std::floor(z * 0.125); /* trim off integer >= 8 */
        n = static_cast<int32_t>(z);
        z -= static_cast<double>(n);
        ih = 0;
        if (q0 > 0) { /* need iq[jz-1] to determine n */
            i = (iq[jz - 1] >> (24 - q0));
            n += i;
            iq[jz - 1] -= i << (24 - q0);
            ih = iq[jz - 1] >> (23 - q0);
        } else if (q0 == 0) {
            ih = iq[jz - 1] >> 23;
        } else if (z >= 0.5) {
            ih = 2;
        }

        if (ih > 0) { /* q > 0.5 */
            n += 1;
            carry = 0;
            for (i = 0; i < jz; i++) { /* compute 1-q */
                j = iq[i];
                if (carry == 0) {
                    if (j != 0) {
                        carry = 1;
                        iq[i] = 0x1000000 - j;
                    }
                } else {
                    iq[i] = 0xffffff - j;
                }
            }
            if (q0 > 0) { /* rare case: chance is 1 in 12 */
                switch (q0) {
                case 1:
                    iq[jz - 1] &= 0x7fffff;
                    break;
                case 2:
                    iq[jz - 1] &= 0x3fffff;
                    break;
                default:
                    break;
                }
            }
            if (ih == 2) {
                z = 1.0 - z;
                if (carry != 0) {
                    z -= twoToThe(q0);
                }
            }
        }

        /* check if recomputation is needed */
        if (z != 0.0) {
            break;
        }
        j = 0;
        for (i = jz - 1; i >= jk; i--) {
            j |= iq[i];
        }
        if (j != 0) {
            break;
        }
        /* need recomputation: every bit of the fraction computed so far is zero */
        for (k = 1; iq[jk - k] == 0; k++) { /* k = no. of terms needed */
        }
        for (i = jz + 1; i <= jz + k; i++) { /* add q[jz+1] to q[jz+k] */
            f[jx + i] = static_cast<double>(ipio2[jv + i]);
            for (j = 0, fw = 0.0; j <= jx; j++) {
                fw += x[j] * f[jx + i - j];
            }
            q[i] = fw;
        }
        jz += k;
    }

    /* chop off zero terms */
    if (z == 0.0) {
        jz -= 1;
        q0 -= 24;
        while (iq[jz] == 0) {
            jz--;
            q0 -= 24;
        }
    } else { /* break z into 24-bit if necessary */
        z = z * twoToThe(-q0);
        if (z >= two24) {
            fw = static_cast<double>(static_cast<int32_t>(twon24 * z));
            iq[jz] = static_cast<int32_t>(z - two24 * fw);
            jz += 1;
            q0 += 24;
            iq[jz] = static_cast<int32_t>(fw);
        } else {
            iq[jz] = static_cast<int32_t>(z);
        }
    }

    /* convert integer "bit" chunk to floating-point value */
    fw = twoToThe(q0);
    for (i = jz; i >= 0; i--) {
        q[i] = fw * static_cast<double>(iq[i]);
        fw *= twon24;
    }

    /* compute PIo2[0,...,jp]*q[jz,...,0] */
    for (i = jz; i >= 0; i--) {
        for (fw = 0.0, k = 0; k <= jp && k <= jz - i; k++) {
            fw += PIo2[k] * q[i + k];
        }
        fq[jz - i] = fw;
    }

    /* compress fq[] into y[] */
    fw = 0.0;
    for (i = jz; i >= 0; i--) {
        fw += fq[i];
    }
    y[0] = (ih == 0) ? fw : -fw;
    fw = fq[0] - fw;
    for (i = 1; i <= jz; i++) {
        fw += fq[i];
    }
    y[1] = (ih == 0) ? fw : -fw;
    return n & 7;
}

// ---------------------------------------------------------------- e_rem_pio2.c
// remPio2(x, y): the remainder of x modulo pi/2 in y[0] + y[1]; returns the multiple n (only its
// low bits matter to the callers). |x| must be above pi/4. Uses kernelRemPio2 for |x| >= 2^20*pi/2.
//
//   invpio2  53 bits of 2/pi
//   pio2_1   first 33 bits of pi/2             pio2_1t  pi/2 - pio2_1
//   pio2_2   second 33 bits of pi/2            pio2_2t  pi/2 - (pio2_1 + pio2_2)
//   pio2_3   third 33 bits of pi/2             pio2_3t  pi/2 - (pio2_1 + pio2_2 + pio2_3)
constexpr double invpio2 = 6.36619772367581382433e-01; /* 0x3FE45F30, 0x6DC9C883 */
constexpr double pio2_1 = 1.57079632673412561417e+00;  /* 0x3FF921FB, 0x54400000 */
constexpr double pio2_1t = 6.07710050650619224932e-11; /* 0x3DD0B461, 0x1A626331 */
constexpr double pio2_2 = 6.07710050630396597660e-11;  /* 0x3DD0B461, 0x1A600000 */
constexpr double pio2_2t = 2.02226624879595063154e-21; /* 0x3BA3198A, 0x2E037073 */
constexpr double pio2_3 = 2.02226624871116645580e-21;  /* 0x3BA3198A, 0x2E000000 */
constexpr double pio2_3t = 8.47842766036889956997e-32; /* 0x397B839A, 0x252049C1 */

int remPio2(double x, double* y) {
    double z, w, t, r, fn;
    double tx[3], ty[2];
    int32_t e0, i, j, nx, n;

    const int32_t hx = highWord(x); /* high word of x */
    const int32_t ix = hx & 0x7fffffff;
    // Up to 9pi/4 the multiple is known from the range alone and one subtraction, good to 85 bits,
    // is enough. Next to a multiple of pi/2 that would cancel, so those go to the medium case.
    if (ix <= 0x400f6a7a) {              /* |x| ~<= 5pi/4 */
        if ((ix & 0xfffff) != 0x921fb) { /* not |x| ~= pi/2 or 2pi/2 */
            if (ix <= 0x4002d97c) {      /* |x| ~<= 3pi/4 */
                if (hx > 0) {
                    z = x - pio2_1; /* one round good to 85 bits */
                    y[0] = z - pio2_1t;
                    y[1] = (z - y[0]) - pio2_1t;
                    return 1;
                }
                z = x + pio2_1;
                y[0] = z + pio2_1t;
                y[1] = (z - y[0]) + pio2_1t;
                return -1;
            }
            if (hx > 0) {
                z = x - 2 * pio2_1;
                y[0] = z - 2 * pio2_1t;
                y[1] = (z - y[0]) - 2 * pio2_1t;
                return 2;
            }
            z = x + 2 * pio2_1;
            y[0] = z + 2 * pio2_1t;
            y[1] = (z - y[0]) + 2 * pio2_1t;
            return -2;
        }
    } else if (ix <= 0x401c463b) {  /* |x| ~<= 9pi/4 */
        if (ix <= 0x4015fdbc) {     /* |x| ~<= 7pi/4 */
            if (ix != 0x4012d97c) { /* not |x| ~= 3pi/2 */
                if (hx > 0) {
                    z = x - 3 * pio2_1;
                    y[0] = z - 3 * pio2_1t;
                    y[1] = (z - y[0]) - 3 * pio2_1t;
                    return 3;
                }
                z = x + 3 * pio2_1;
                y[0] = z + 3 * pio2_1t;
                y[1] = (z - y[0]) + 3 * pio2_1t;
                return -3;
            }
        } else if (ix != 0x401921fb) { /* not |x| ~= 4pi/2 */
            if (hx > 0) {
                z = x - 4 * pio2_1;
                y[0] = z - 4 * pio2_1t;
                y[1] = (z - y[0]) - 4 * pio2_1t;
                return 4;
            }
            z = x + 4 * pio2_1;
            y[0] = z + 4 * pio2_1t;
            y[1] = (z - y[0]) + 4 * pio2_1t;
            return -4;
        }
    }
    if (ix < 0x413921fb) { /* |x| ~< 2^20*(pi/2), medium size */
        // fn = x*(2/pi) rounded to the nearest integer: adding and subtracting 1.5*2^52 rounds.
        fn = (x * invpio2 + 0x1.8p52) - 0x1.8p52;
        n = static_cast<int32_t>(fn);
        r = x - fn * pio2_1;
        w = fn * pio2_1t; /* 1st round good to 85 bit */
        j = ix >> 20;
        y[0] = r - w;
        i = j - ((highWord(y[0]) >> 20) & 0x7ff);
        if (i > 16) { /* 2nd iteration needed, good to 118 */
            t = r;
            w = fn * pio2_2;
            r = t - w;
            w = fn * pio2_2t - ((t - r) - w);
            y[0] = r - w;
            i = j - ((highWord(y[0]) >> 20) & 0x7ff);
            if (i > 49) { /* 3rd iteration need, 151 bits acc */
                t = r;    /* will cover all possible cases */
                w = fn * pio2_3;
                r = t - w;
                w = fn * pio2_3t - ((t - r) - w);
                y[0] = r - w;
            }
        }
        y[1] = (r - y[0]) - w;
        return n;
    }
    /* all other (large) arguments */
    if (ix >= 0x7ff00000) { /* x is inf or NaN */
        y[0] = y[1] = x - x;
        return 0;
    }
    /* set z = scalbn(|x|, ilogb(x) - 23) */
    e0 = (ix >> 20) - 1046; /* e0 = ilogb(z) - 23 */
    z = fromWords(ix - (e0 << 20), lowWord(x));
    for (i = 0; i < 2; i++) {
        tx[i] = static_cast<double>(static_cast<int32_t>(z));
        z = (z - tx[i]) * two24;
    }
    tx[2] = z;
    nx = 3;
    while (tx[nx - 1] == 0.0) { /* skip zero term */
        nx--;
    }
    n = kernelRemPio2(tx, ty, e0, nx);
    if (hx < 0) {
        y[0] = -ty[0];
        y[1] = -ty[1];
        return -n;
    }
    y[0] = ty[0];
    y[1] = ty[1];
    return n;
}

// ---------------------------------------------------------------- k_log.h
// kLog1p(f): log(1 + f) - f for 1 + f in ~[sqrt(2)/2, sqrt(2)].
//
// With s = f / (2 + f):  log(1 + f) = log(1 + s) - log(1 - s) = 2s + 2/3 s^3 + 2/5 s^5 + ...
//                                   = 2s + s*R,
// where R ~ Lg1*s^2 + Lg2*s^4 + ... + Lg7*s^14 on [0, 0.1716], error below 2^-58.45. Since
// 2s = f - s*f = f - hfsq + s*hfsq with hfsq = f*f/2,  log(1 + f) = f - (hfsq - s*(hfsq + R)).
// The caller adds the final terms, in the base it wants.
constexpr double Lg1 = 6.666666666666735130e-01; /* 3FE55555 55555593 */
constexpr double Lg2 = 3.999999999940941908e-01; /* 3FD99999 9997FA04 */
constexpr double Lg3 = 2.857142874366239149e-01; /* 3FD24924 94229359 */
constexpr double Lg4 = 2.222219843214978396e-01; /* 3FCC71C5 1D8E78AF */
constexpr double Lg5 = 1.818357216161805012e-01; /* 3FC74664 96CB03DE */
constexpr double Lg6 = 1.531383769920937332e-01; /* 3FC39A09 D078C69F */
constexpr double Lg7 = 1.479819860511658591e-01; /* 3FC2F112 DF3E5244 */

double kLog1p(double f) {
    const double s = f / (2.0 + f);
    const double z = s * s;
    const double w = z * z;
    const double t1 = w * (Lg2 + w * (Lg4 + w * Lg6));
    const double t2 = z * (Lg1 + w * (Lg3 + w * (Lg5 + w * Lg7)));
    const double R = t2 + t1;
    const double hfsq = 0.5 * f * f;
    return s * (hfsq + R);
}
} // namespace

// ---------------------------------------------------------------- s_sin.c, s_cos.c, s_tan.c
// Let S, C and T denote sin, cos and tan on [-pi/4, pi/4]. Reduce the argument x to
// y1 + y2 = x - k*pi/2 in [-pi/4, pi/4] and let n = k mod 4. Then
//
//      n        sin(x)      cos(x)        tan(x)
//     ----------------------------------------------
//      0          S           C             T
//      1          C          -S           -1/T
//      2         -S          -C             T
//      3         -C           S           -1/T
//
// trig(+-Infinity) and trig(NaN) are NaN.

double sin(double x) {
    double y[2];
    const int32_t ix = highWord(x) & 0x7fffffff;
    if (ix <= 0x3fe921fb) {    /* |x| ~< pi/4 */
        if (ix < 0x3e500000) { /* |x| < 2**-26 */
            return x;
        }
        return kernelSin(x, 0.0, 0);
    }
    if (ix >= 0x7ff00000) { /* sin(Inf or NaN) is NaN */
        return x - x;
    }
    /* argument reduction needed */
    const int n = remPio2(x, y);
    switch (n & 3) {
    case 0:
        return kernelSin(y[0], y[1], 1);
    case 1:
        return kernelCos(y[0], y[1]);
    case 2:
        return -kernelSin(y[0], y[1], 1);
    default:
        return -kernelCos(y[0], y[1]);
    }
}

double cos(double x) {
    double y[2];
    const int32_t ix = highWord(x) & 0x7fffffff;
    if (ix <= 0x3fe921fb) {    /* |x| ~< pi/4 */
        if (ix < 0x3e46a09e) { /* |x| < 2**-27 * sqrt(2) */
            return 1.0;
        }
        return kernelCos(x, 0.0);
    }
    if (ix >= 0x7ff00000) { /* cos(Inf or NaN) is NaN */
        return x - x;
    }
    /* argument reduction needed */
    const int n = remPio2(x, y);
    switch (n & 3) {
    case 0:
        return kernelCos(y[0], y[1]);
    case 1:
        return -kernelSin(y[0], y[1], 1);
    case 2:
        return -kernelCos(y[0], y[1]);
    default:
        return kernelSin(y[0], y[1], 1);
    }
}

double tan(double x) {
    double y[2];
    const int32_t ix = highWord(x) & 0x7fffffff;
    if (ix <= 0x3fe921fb) {    /* |x| ~< pi/4 */
        if (ix < 0x3e400000) { /* |x| < 2**-27 */
            return x;
        }
        return kernelTan(x, 0.0, 1);
    }
    if (ix >= 0x7ff00000) { /* tan(Inf or NaN) is NaN */
        return x - x;
    }
    /* argument reduction needed */
    const int n = remPio2(x, y);
    return kernelTan(y[0], y[1], 1 - ((n & 1) << 1)); /* 1 -- n even, -1 -- n odd */
}

// ---------------------------------------------------------------- s_atan.c
//  1. Reduce x to positive by atan(x) = -atan(-x).
//  2. According to the integer k = 4t + 0.25 chopped, t = x, the argument is further reduced to one
//     of the following intervals and the arctangent of t is evaluated by the corresponding formula:
//
//       [0, 7/16]       atan(x) = t - t^3*(a1 + t^2*(a2 + ... (a10 + t^2*a11) ...))
//       [7/16, 11/16]   atan(x) = atan(1/2) + atan((t - 0.5) / (1 + t/2))
//       [11/16, 19/16]  atan(x) = atan(1)   + atan((t - 1) / (1 + t))
//       [19/16, 39/16]  atan(x) = atan(3/2) + atan((t - 1.5) / (1 + 1.5t))
//       [39/16, INF]    atan(x) = atan(INF) + atan(-1/t)
namespace {
constexpr double atanhi[] = {
    4.63647609000806093515e-01, /* atan(0.5)hi 0x3FDDAC67, 0x0561BB4F */
    7.85398163397448278999e-01, /* atan(1.0)hi 0x3FE921FB, 0x54442D18 */
    9.82793723247329054082e-01, /* atan(1.5)hi 0x3FEF730B, 0xD281F69B */
    1.57079632679489655800e+00, /* atan(inf)hi 0x3FF921FB, 0x54442D18 */
};
constexpr double atanlo[] = {
    2.26987774529616870924e-17, /* atan(0.5)lo 0x3C7A2B7F, 0x222F65E2 */
    3.06161699786838301793e-17, /* atan(1.0)lo 0x3C81A626, 0x33145C07 */
    1.39033110312309984516e-17, /* atan(1.5)lo 0x3C700788, 0x7AF0CBBD */
    6.12323399573676603587e-17, /* atan(inf)lo 0x3C91A626, 0x33145C07 */
};
constexpr double aT[] = {
    3.33333333333329318027e-01,  /* 0x3FD55555, 0x5555550D */
    -1.99999999998764832476e-01, /* 0xBFC99999, 0x9998EBC4 */
    1.42857142725034663711e-01,  /* 0x3FC24924, 0x920083FF */
    -1.11111104054623557880e-01, /* 0xBFBC71C6, 0xFE231671 */
    9.09088713343650656196e-02,  /* 0x3FB745CD, 0xC54C206E */
    -7.69187620504482999495e-02, /* 0xBFB3B0F2, 0xAF749A6D */
    6.66107313738753120669e-02,  /* 0x3FB10D66, 0xA0D03D51 */
    -5.83357013379057348645e-02, /* 0xBFADDE2D, 0x52DEFD9A */
    4.97687799461593236017e-02,  /* 0x3FA97B4B, 0x24760DEB */
    -3.65315727442169155270e-02, /* 0xBFA2B444, 0x2C6A6C2F */
    1.62858201153657823623e-02,  /* 0x3F90AD3A, 0xE322DA11 */
};
} // namespace

double atan(double x) {
    double w, s1, s2, z;
    int32_t id;

    const int32_t hx = highWord(x);
    const int32_t ix = hx & 0x7fffffff;
    if (ix >= 0x44100000) { /* if |x| >= 2^66 */
        if (ix > 0x7ff00000 || (ix == 0x7ff00000 && lowWord(x) != 0)) {
            return x + x; /* NaN */
        }
        if (hx > 0) {
            return atanhi[3] + atanlo[3];
        }
        return -atanhi[3] - atanlo[3];
    }
    if (ix < 0x3fdc0000) {     /* |x| < 0.4375 */
        if (ix < 0x3e400000) { /* |x| < 2^-27 */
            return x;
        }
        id = -1;
    } else {
        x = std::fabs(x);
        if (ix < 0x3ff30000) {     /* |x| < 1.1875 */
            if (ix < 0x3fe60000) { /* 7/16 <= |x| < 11/16 */
                id = 0;
                x = (2.0 * x - 1.0) / (2.0 + x);
            } else { /* 11/16 <= |x| < 19/16 */
                id = 1;
                x = (x - 1.0) / (x + 1.0);
            }
        } else {
            if (ix < 0x40038000) { /* |x| < 2.4375 */
                id = 2;
                x = (x - 1.5) / (1.0 + 1.5 * x);
            } else { /* 2.4375 <= |x| < 2^66 */
                id = 3;
                x = -1.0 / x;
            }
        }
    }
    /* end of argument reduction */
    z = x * x;
    w = z * z;
    /* break sum from i=0 to 10 aT[i]z**(i+1) into odd and even poly */
    s1 = z * (aT[0] + w * (aT[2] + w * (aT[4] + w * (aT[6] + w * (aT[8] + w * aT[10])))));
    s2 = w * (aT[1] + w * (aT[3] + w * (aT[5] + w * (aT[7] + w * aT[9]))));
    if (id < 0) {
        return x - x * (s1 + s2);
    }
    z = atanhi[id] - ((x * (s1 + s2) - atanlo[id]) - x);
    return (hx < 0) ? -z : z;
}

// ---------------------------------------------------------------- e_atan2.c
//  1. Reduce y to positive by atan2(y, x) = -atan2(-y, x).
//  2. Reduce x to positive by (if x and y are unexceptional):
//         ARG (x + iy) = arctan(y/x)          ... if x > 0,
//         ARG (x + iy) = pi - arctan[y/(-x)]  ... if x < 0.
//
// Special cases:
//     ATAN2((anything), NaN) is NaN;                  ATAN2(NaN, (anything)) is NaN;
//     ATAN2(+-0, +(anything but NaN)) is +-0;         ATAN2(+-0, -(anything but NaN)) is +-pi;
//     ATAN2(+-(anything but 0 and NaN), 0) is +-pi/2;
//     ATAN2(+-(anything but INF and NaN), +INF) is +-0;
//     ATAN2(+-(anything but INF and NaN), -INF) is +-pi;
//     ATAN2(+-INF, +INF) is +-pi/4;                   ATAN2(+-INF, -INF) is +-3pi/4;
//     ATAN2(+-INF, (anything but 0, NaN and INF)) is +-pi/2.
namespace {
constexpr double tiny = 1.0e-300;
constexpr double pi_o_4 = 7.8539816339744827900E-01; /* 0x3FE921FB, 0x54442D18 */
constexpr double pi_o_2 = 1.5707963267948965580E+00; /* 0x3FF921FB, 0x54442D18 */
constexpr double pi = 3.1415926535897931160E+00;     /* 0x400921FB, 0x54442D18 */
constexpr double pi_lo = 1.2246467991473531772E-16;  /* 0x3CA1A626, 0x33145C07 */
} // namespace

double atan2(double y, double x) {
    double z;

    const int32_t hx = highWord(x), hy = highWord(y);
    const uint32_t lx = lowWord(x), ly = lowWord(y);
    const int32_t ix = hx & 0x7fffffff, iy = hy & 0x7fffffff;
    if (std::isnan(x) || std::isnan(y)) { /* x or y is NaN */
        return x + y;
    }
    if (hx == 0x3ff00000 && lx == 0) { /* x = 1.0 */
        return atan(y);
    }
    int32_t m = ((hy >> 31) & 1) | ((hx >> 30) & 2); /* 2*sign(x) + sign(y) */

    /* when y = 0 */
    if ((static_cast<uint32_t>(iy) | ly) == 0) {
        switch (m) {
        case 0:
        case 1:
            return y; /* atan(+-0, +anything) = +-0 */
        case 2:
            return pi + tiny; /* atan(+0, -anything) = pi */
        default:
            return -pi - tiny; /* atan(-0, -anything) = -pi */
        }
    }
    /* when x = 0 */
    if ((static_cast<uint32_t>(ix) | lx) == 0) {
        return (hy < 0) ? -pi_o_2 - tiny : pi_o_2 + tiny;
    }
    /* when x is INF */
    if (ix == 0x7ff00000) {
        if (iy == 0x7ff00000) {
            switch (m) {
            case 0:
                return pi_o_4 + tiny; /* atan(+INF, +INF) */
            case 1:
                return -pi_o_4 - tiny; /* atan(-INF, +INF) */
            case 2:
                return 3.0 * pi_o_4 + tiny; /* atan(+INF, -INF) */
            default:
                return -3.0 * pi_o_4 - tiny; /* atan(-INF, -INF) */
            }
        }
        switch (m) {
        case 0:
            return 0.0; /* atan(+..., +INF) */
        case 1:
            return -0.0; /* atan(-..., +INF) */
        case 2:
            return pi + tiny; /* atan(+..., -INF) */
        default:
            return -pi - tiny; /* atan(-..., -INF) */
        }
    }
    /* when y is INF */
    if (iy == 0x7ff00000) {
        return (hy < 0) ? -pi_o_2 - tiny : pi_o_2 + tiny;
    }

    /* compute y/x */
    const int32_t k = (iy - ix) >> 20;
    if (k > 60) { /* |y/x| > 2**60 */
        z = pi_o_2 + 0.5 * pi_lo;
        m &= 1;
    } else if (hx < 0 && k < -60) { /* 0 > |y|/x > -2**-60 */
        z = 0.0;
    } else { /* safe to do y/x */
        z = atan(std::fabs(y / x));
    }
    switch (m) {
    case 0:
        return z; /* atan(+, +) */
    case 1:
        return -z; /* atan(-, +) */
    case 2:
        return pi - (z - pi_lo); /* atan(+, -) */
    default:
        return (z - pi_lo) - pi; /* atan(-, -) */
    }
}

// ---------------------------------------------------------------- e_exp.c
//  1. Argument reduction: given x, find r and an integer k such that
//         x = k*ln2 + r,   |r| <= 0.5*ln2 ~ 0.34658.
//     r is represented as r = hi - lo for better accuracy.
//  2. Approximation of exp(r) by a special rational function on [0, 0.34658]: write
//         R(r^2) = r*(exp(r) + 1) / (exp(r) - 1) = 2 + r*r/6 - r^4/360 + ...
//     A Remez polynomial of degree 5 approximates R with an error below 2^-59:
//         R(z) ~ 2.0 + P1*z + P2*z^2 + P3*z^3 + P4*z^4 + P5*z^5,   z = r*r.
//     Then  exp(r) = 1 + 2r / (R - r) = 1 + r + r*R1(r) / (2 - R1(r))   (for better accuracy),
//     where R1(r) = r - (P1*r^2 + P2*r^4 + ... + P5*r^10).
//  3. Scale back: exp(x) = 2^k * exp(r).
//
// exp(INF) is INF, exp(NaN) is NaN, exp(-INF) is 0; exp(x) overflows above 709.78 and underflows
// below -745.13. The error is always below 1 ulp. exp(1) is Math.E (a Mozilla addition: the
// formula would be 1 ulp off).
namespace {
constexpr double halF[2] = {0.5, -0.5};
constexpr double o_threshold = 7.09782712893383973096e+02;  /* 0x40862E42, 0xFEFA39EF */
constexpr double u_threshold = -7.45133219101941108420e+02; /* 0xc0874910, 0xD52D3051 */
constexpr double ln2HI[2] = {6.93147180369123816490e-01,    /* 0x3fe62e42, 0xfee00000 */
                             -6.93147180369123816490e-01};  /* 0xbfe62e42, 0xfee00000 */
constexpr double ln2LO[2] = {1.90821492927058770002e-10,    /* 0x3dea39ef, 0x35793c76 */
                             -1.90821492927058770002e-10};  /* 0xbdea39ef, 0x35793c76 */
constexpr double invln2 = 1.44269504088896338700e+00;       /* 0x3ff71547, 0x652b82fe */
constexpr double P1 = 1.66666666666666019037e-01;           /* 0x3FC55555, 0x5555553E */
constexpr double P2 = -2.77777777770155933842e-03;          /* 0xBF66C16C, 0x16BEBD93 */
constexpr double P3 = 6.61375632143793436117e-05;           /* 0x3F11566A, 0xAF25DE2C */
constexpr double P4 = -1.65339022054652515390e-06;          /* 0xBEBBBD41, 0xC5D26BF1 */
constexpr double P5 = 4.13813679705723846039e-08;           /* 0x3E663769, 0x72BEA4D0 */
constexpr double E = 2.7182818284590452354;                 /* e */
constexpr double twom1000 = 9.33263618503218878990e-302;    /* 2**-1000 = 0x01700000, 0 */
} // namespace

double exp(double x) {
    double y, hi = 0.0, lo = 0.0, c, t, twopk;
    int32_t k = 0;

    uint32_t hx = static_cast<uint32_t>(highWord(x));
    const int32_t xsb = static_cast<int32_t>((hx >> 31) & 1); /* sign bit of x */
    hx &= 0x7fffffff;                                         /* high word of |x| */

    /* filter out non-finite argument */
    if (hx >= 0x40862E42) { /* if |x| >= 709.78... */
        if (hx >= 0x7ff00000) {
            if (((hx & 0xfffff) | lowWord(x)) != 0) {
                return x + x; /* NaN */
            }
            return (xsb == 0) ? x : 0.0; /* exp(+-inf) = {inf, 0} */
        }
        if (x > o_threshold) {
            return infinity; /* overflow */
        }
        if (x < u_threshold) {
            return 0.0; /* underflow */
        }
    }

    /* argument reduction */
    if (hx > 0x3fd62e42) {     /* if |x| > 0.5 ln2 */
        if (hx < 0x3FF0A2B2) { /* and |x| < 1.5 ln2 */
            if (x == 1.0) {
                return E;
            }
            hi = x - ln2HI[xsb];
            lo = ln2LO[xsb];
            k = 1 - xsb - xsb;
        } else {
            k = static_cast<int32_t>(invln2 * x + halF[xsb]);
            t = k;
            hi = x - t * ln2HI[0]; /* t*ln2HI is exact here */
            lo = t * ln2LO[0];
        }
        x = hi - lo;
    } else if (hx < 0x3e300000) { /* when |x| < 2**-28 */
        return 1.0 + x;
    } else {
        k = 0;
    }

    /* x is now in primary range */
    t = x * x;
    if (k >= -1021) {
        twopk = fromWords((0x3ff + k) << 20, 0);
    } else {
        twopk = fromWords((0x3ff + (k + 1000)) << 20, 0);
    }
    c = x - t * (P1 + t * (P2 + t * (P3 + t * (P4 + t * P5))));
    if (k == 0) {
        return 1.0 - ((x * c) / (c - 2.0) - x);
    }
    y = 1.0 - ((lo - (x * c) / (2.0 - c)) - hi);
    if (k >= -1021) {
        if (k == 1024) {
            return y * 2.0 * 0x1p1023;
        }
        return y * twopk;
    }
    return y * twopk * twom1000;
}

// ---------------------------------------------------------------- e_log2.c
// The base 2 logarithm of x. Reduces x to {k, 1 + f} with x = 2^k * (1 + f) and
// sqrt(2)/2 < 1 + f < sqrt(2), calls the kernel, then does the combining and scaling steps
//     log2(x) = (f - 0.5*f*f + kLog1p(f)) / ln2 + k
// in not-quite-routine extra precision.
//
// log2(x) is NaN if x < 0 (including -INF); log2(+INF) is +INF; log2(0) is -INF; log2(NaN) is NaN.
namespace {
constexpr double two54 = 1.80143985094819840000e+16;   /* 0x43500000, 0x00000000 */
constexpr double ivln2hi = 1.44269504072144627571e+00; /* 0x3ff71547, 0x65200000 */
constexpr double ivln2lo = 1.67517131648865118353e-10; /* 0x3de705fc, 0x2eefa200 */
} // namespace

double log2(double x) {
    double f, hfsq, hi, lo, r, val_hi, val_lo, w, y;
    int32_t i, k;

    int32_t hx = highWord(x);
    const uint32_t lx = lowWord(x);

    k = 0;
    if (hx < 0x00100000) { /* x < 2**-1022 */
        if ((static_cast<uint32_t>(hx & 0x7fffffff) | lx) == 0) {
            return -infinity; /* log(+-0) = -inf */
        }
        if (hx < 0) {
            return std::numeric_limits<double>::quiet_NaN(); /* log(-#) = NaN */
        }
        k -= 54;
        x *= two54; /* subnormal number, scale up x */
        hx = highWord(x);
    }
    if (hx >= 0x7ff00000) {
        return x + x;
    }
    if (hx == 0x3ff00000 && lx == 0) {
        return 0.0; /* log(1) = +0 */
    }
    k += (hx >> 20) - 1023;
    hx &= 0x000fffff;
    i = (hx + 0x95f64) & 0x100000;
    x = withHighWord(x, hx | (i ^ 0x3ff00000)); /* normalize x or x/2 */
    k += (i >> 20);
    y = static_cast<double>(k);
    f = x - 1.0;
    hfsq = 0.5 * f * f;
    r = kLog1p(f);

    // f - hfsq must (for args near 1) be evaluated in extra precision to avoid a large cancellation
    // when x is near sqrt(2) or 1/sqrt(2). Not combining hfsq with r also keeps r small, so that
    // extra precision is not needed for terms involving r. The splitting of f - hfsq as hi + lo
    // follows Dekker, combined with the clear-low-bits step.
    //
    // y must (for args near sqrt(2) and 1/sqrt(2)) be added in extra precision to avoid a very
    // large cancellation when x is very near these values. Unlike the above cancellations, this
    // problem is specific to base 2. The multi-precision calculations for the multiplications are
    // routine.
    hi = withLowWord(f - hfsq, 0);
    lo = (f - hi) - hfsq + r;
    val_hi = hi * ivln2hi;
    val_lo = (lo + hi) * ivln2lo + lo * ivln2hi;

    /* spadd(val_hi, val_lo, y) */
    w = y + val_hi;
    val_lo += (y - w) + val_hi;
    val_hi = w;

    return val_lo + val_hi;
}

// ---------------------------------------------------------------- e_hypot.c
// If z = x*x + y*y has an error below sqrt(2)/2 ulp, then sqrt(z) has an error below 1 ulp. So
// x*x + y*y is computed with some care, assuming x > y > 0:
//
//  1. if x > 2y, use  x1*x1 + (y*y + (x2*(x + x1)))  for x*x + y*y,
//     where x1 = x with the lower 32 bits cleared and x2 = x - x1; else
//  2. if x <= 2y, use  t1*y1 + ((x - y)*(x - y) + (t1*y2 + t2*y)),
//     where t1 = 2x with the lower 32 bits cleared, t2 = 2x - t1, y1 = y with the lower 32 bits
//     chopped and y2 = y - y1.
//
// The arguments are scaled when one of them is too large or too tiny. hypot(x, y) is INF if x or y
// is +-INF; otherwise NaN if x or y is NaN. The error is below 1 ulp.
double hypot(double x, double y) {
    double a, b, t1, t2, y1, y2, w;
    int32_t j, k;

    int32_t ha = highWord(x) & 0x7fffffff;
    int32_t hb = highWord(y) & 0x7fffffff;
    if (hb > ha) {
        a = y;
        b = x;
        j = ha;
        ha = hb;
        hb = j;
    } else {
        a = x;
        b = y;
    }
    a = std::fabs(a);
    b = std::fabs(b);
    if ((ha - hb) > 0x3c00000) { /* x/y > 2**60 */
        return a + b;
    }
    k = 0;
    if (ha > 0x5f300000) {      /* a > 2**500 */
        if (ha >= 0x7ff00000) { /* Inf or NaN */
            w = a + b;          /* NaN, unless one of them is infinite */
            if (((static_cast<uint32_t>(ha) & 0xfffff) | lowWord(a)) == 0) {
                w = a;
            }
            if ((static_cast<uint32_t>(hb ^ 0x7ff00000) | lowWord(b)) == 0) {
                w = b;
            }
            return w;
        }
        /* scale a and b by 2**-600 */
        ha -= 0x25800000;
        hb -= 0x25800000;
        k += 600;
        a = withHighWord(a, ha);
        b = withHighWord(b, hb);
    }
    if (hb < 0x20b00000) {      /* b < 2**-500 */
        if (hb <= 0x000fffff) { /* subnormal b or 0 */
            if ((static_cast<uint32_t>(hb) | lowWord(b)) == 0) {
                return a;
            }
            // ha and hb keep their values from before this scaling, as in the original: the
            // split below is then uneven but still exact, and the result must not change.
            t1 = fromWords(0x7fd00000, 0); /* t1 = 2^1022 */
            b *= t1;
            a *= t1;
            k -= 1022;
        } else {              /* scale a and b by 2^600 */
            ha += 0x25800000; /* a *= 2^600 */
            hb += 0x25800000; /* b *= 2^600 */
            k -= 600;
            a = withHighWord(a, ha);
            b = withHighWord(b, hb);
        }
    }
    /* medium size a and b */
    w = a - b;
    if (w > b) {
        t1 = fromWords(ha, 0);
        t2 = a - t1;
        w = std::sqrt(t1 * t1 - (b * (-b) - t2 * (a + t1)));
    } else {
        a = a + a;
        y1 = fromWords(hb, 0);
        y2 = b - y1;
        t1 = fromWords(ha + 0x00100000, 0);
        t2 = a - t1;
        w = std::sqrt(t1 * y1 - (w * (-w) - (t1 * y2 + t2 * b)));
    }
    if (k != 0) {
        t1 = fromWords((1023 + k) << 20, 0);
        return t1 * w;
    }
    return w;
}
} // namespace prkos::terrain::fdlibm
