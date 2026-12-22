#pragma once
#include "prkos/procgen/vegetation/plant.hpp"
#include <algorithm>
#include <cmath>

namespace prkos::vegetation {
inline double unit(double x) {
    return std::clamp(x, 0., 1.);
}
inline double smooth(double x) {
    x = unit(x);
    return x * x * (3 - 2 * x);
}
inline double lengthOf(Vec2 v) {
    return std::sqrt(math::dot(v, v));
}
inline Vec2 turn(Vec2 v, double a) {
    // Generation must match between compilers. Reduce to the nearest quadrant before
    // evaluating sine and cosine on [-pi/4, pi/4] with contraction disabled.
    constexpr double quarter = 90 * degree;
    int quadrant = int(std::round(a / quarter));
    const double x = a - quadrant * quarter, z = x * x;
    double s = x, c = 1, st = x, ct = 1;
    for (int n = 2; n <= 16; n += 2) {
        st *= -z / (n * (n + 1));
        ct *= -z / (n * (n - 1));
        s += st;
        c += ct;
    }
    const Vec2 p{v.x * c + v.y * s, v.y * c - v.x * s};
    switch ((quadrant % 4 + 4) % 4) {
    case 1:
        return {p.y, -p.x};
    case 2:
        return {-p.x, -p.y};
    case 3:
        return {-p.y, p.x};
    default:
        return p;
    }
}
inline int section(const Form& f, double s) {
    int i = 0;
    while (i < 3 && s > f.arc[i + 1]) {
        ++i;
    }
    return i;
}
inline double fraction(int i) {
    return (i + 1) * .25;
}
inline constexpr double flutter = .07;
} // namespace prkos::vegetation
