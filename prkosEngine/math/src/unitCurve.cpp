#include "prkos/math/unitCurve.hpp"

namespace prkos::math {
namespace {
constexpr int n = UnitCurve::intervals;

// The value of the column `to` where the monotonic column `from` (rising when sign > 0) passes q.
double lookup(const std::array<double, n + 1>& from, const std::array<double, n + 1>& to, double q,
              double sign) {
    if (sign * (q - from[0]) <= 0) {
        return to[0];
    }
    if (sign * (q - from[n]) >= 0) {
        return to[n];
    }
    int lo = 0;
    int hi = n;
    while (hi - lo > 1) {
        const int mid = (lo + hi) >> 1;
        if (sign * (from[mid] - q) < 0) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    const double d = from[hi] - from[lo];
    const double f = d != 0 ? (q - from[lo]) / d : 0;
    return to[lo] + (to[hi] - to[lo]) * f;
}
} // namespace

UnitCurve::UnitCurve(const UnitCurveHandles& handles, bool falling) : handles_(handles), falling_(falling) {
    const double y0 = falling ? 1 : 0;
    const double y3 = 1 - y0;
    for (int i = 0; i <= n; ++i) {
        const double s = static_cast<double>(i) / n;
        const double m = 1 - s;
        const double b1 = 3 * m * m * s;
        const double b2 = 3 * m * s * s;
        const double b3 = s * s * s;
        xs_[i] = b1 * handles[0] + b2 * handles[2] + b3;
        ys_[i] = m * m * m * y0 + b1 * handles[1] + b2 * handles[3] + b3 * y3;
    }
}

double UnitCurve::at(double u) const {
    return lookup(xs_, ys_, u, 1);
}

double UnitCurve::inverse(double y) const {
    return lookup(ys_, xs_, y, falling_ ? -1 : 1);
}

} // namespace prkos::math
