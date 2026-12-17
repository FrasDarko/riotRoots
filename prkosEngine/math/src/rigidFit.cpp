#include "prkos/math/rigidFit.hpp"

#include <cmath>

namespace prkos::math {

std::optional<RigidFit2> fitRigid2(std::span<const Vec2> source, std::span<const Vec2> destination,
                                   std::span<const double> weights) {
    double total = 0;
    Vec2 s;
    Vec2 d;
    for (std::size_t i = 0; i < source.size(); ++i) {
        const double k = weights[i];
        if (!(k > 0)) {
            continue;
        }
        total += k;
        s.x += k * source[i].x;
        s.y += k * source[i].y;
        d.x += k * destination[i].x;
        d.y += k * destination[i].y;
    }
    if (total <= 1e-9) {
        return std::nullopt;
    }
    s = {s.x / total, s.y / total};
    d = {d.x / total, d.y / total};

    double dotSum = 0;
    double crossSum = 0;
    for (std::size_t i = 0; i < source.size(); ++i) {
        const double k = weights[i];
        if (!(k > 0)) {
            continue;
        }
        const double ax = source[i].x - s.x;
        const double ay = source[i].y - s.y;
        const double bx = destination[i].x - d.x;
        const double by = destination[i].y - d.y;
        dotSum += k * (ax * bx + ay * by);
        crossSum += k * (ax * by - ay * bx);
    }
    const double angle = std::atan2(crossSum, dotSum);
    const double c = std::cos(angle);
    const double sn = std::sin(angle);
    return RigidFit2{angle,
                     {d.x - (c * s.x - sn * s.y), d.y - (sn * s.x + c * s.y)},
                     std::hypot(dotSum, crossSum) / total,
                     s,
                     d};
}

} // namespace prkos::math
