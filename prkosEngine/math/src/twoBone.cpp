#include "prkos/math/twoBone.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::math {

TwoBoneReach reachTwoBone(Vec3 root, Vec3 target, double upper, double lower, Vec3 pole,
                          const TwoBoneLimits& limits) {
    Vec3 d = target - root;
    double dl = length(d);
    const double distance = dl;
    if (dl < 1e-9) {
        d = limits.directionIfNone.value_or(Vec3{0, -1, 0});
        dl = limits.shortest;
    }
    const Vec3 u = d * (1 / dl);
    if (limits.softBand > 0) {
        const double s = std::min(limits.softBand, 0.5 * (limits.longest - limits.shortest));
        const double d0 = limits.longest - s;
        const double d1 = limits.shortest + s;
        if (dl > d0) {
            dl = d0 + s * (1 - std::exp(-(dl - d0) / s));
        } else if (dl < d1) {
            dl = d1 - s * (1 - std::exp(-(d1 - dl) / s));
        }
    }
    dl = std::max(limits.shortest, std::min(limits.longest, dl));

    // The bend plane: the pole made orthogonal to the reach direction.
    Vec3 pp = pole - u * dot(pole, u);
    if (length(pp) < 1e-6) {
        pp = limits.poleIfNone.value_or(Vec3{1, 0, 0});
    }
    pp = normalized(pp);
    const double cosH =
        std::max(-1.0, std::min(1.0, (upper * upper + dl * dl - lower * lower) / (2 * upper * dl)));
    const double sinH = std::sqrt(1 - cosH * cosH);
    return {root + (u * (upper * cosH) + pp * (upper * sinH)), madd(root, u, dl), u, pp, distance};
}

} // namespace prkos::math
