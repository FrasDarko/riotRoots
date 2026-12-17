#include "prkos/collision/surface.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::collision {
using math::Vec2;

std::optional<Vec2> surfaceOnLine(SolidQuery solid, Vec2 p, Vec2 n, double up, double down) {
    const double step = 0.5;
    const double sx = n.x * step;
    const double sy = n.y * step;
    Vec2 a;
    Vec2 b;
    double x = p.x;
    double y = p.y;
    if (solid(x, y)) {
        for (int k = 0; solid(x + sx, y + sy); ++k) {
            if (k * step >= up) {
                return std::nullopt;
            }
            x += sx;
            y += sy;
        }
        a = {x + sx, y + sy};
        b = {x, y};
    } else {
        for (int k = 0; !solid(x - sx, y - sy); ++k) {
            if (k * step >= down) {
                return std::nullopt;
            }
            x -= sx;
            y -= sy;
        }
        a = {x, y};
        b = {x - sx, y - sy};
    }
    // a is outside and b inside, half a unit apart: halve four times.
    for (int i = 0; i < 4; ++i) {
        const Vec2 m{(a.x + b.x) / 2, (a.y + b.y) / 2};
        if (solid(m.x, m.y)) {
            b = m;
        } else {
            a = m;
        }
    }
    return Vec2{(a.x + b.x) / 2, (a.y + b.y) / 2};
}

std::optional<SurfacePoint> surfaceAlong(SolidQuery solid, Vec2 p, Vec2 n, double up, double down) {
    const auto q = surfaceOnLine(solid, p, n, up, down);
    if (!q) {
        return std::nullopt;
    }
    const Vec2 t{-n.y, n.x};
    const auto qa = surfaceOnLine(solid, {p.x - t.x * 1.5, p.y - t.y * 1.5}, n, up + 3, down + 3);
    const auto qb = surfaceOnLine(solid, {p.x + t.x * 1.5, p.y + t.y * 1.5}, n, up + 3, down + 3);
    if (!qa || !qb) {
        return SurfacePoint{*q, n, std::numeric_limits<double>::infinity()};
    }
    // The heights of the three along n; the chord's normal, toward n.
    const auto height = [&](Vec2 r) { return (r.x - p.x) * n.x + (r.y - p.y) * n.y; };
    const double h0 = height(*q);
    const double ha = height(*qa);
    const double hb = height(*qb);
    const double slope = (hb - ha) / 3;
    const double l = std::hypot(1.0, slope);
    return SurfacePoint{*q, {(n.x - t.x * slope) / l, (n.y - t.y * slope) / l}, std::abs(ha + hb - 2 * h0)};
}

std::optional<double> rayDistance(SolidQuery solid, Vec2 p, Vec2 d, double length) {
    if (solid(p.x, p.y)) {
        return 0.0;
    }
    double a = 0;
    for (double s = 0.5; s <= length; s += 0.5) {
        if (solid(p.x + d.x * s, p.y + d.y * s)) {
            double lo = a;
            double hi = s;
            for (int k = 0; k < 4; ++k) {
                const double m = (lo + hi) / 2;
                if (solid(p.x + d.x * m, p.y + d.y * m)) {
                    hi = m;
                } else {
                    lo = m;
                }
            }
            return (lo + hi) / 2;
        }
        a = s;
    }
    return std::nullopt;
}

std::optional<double> leaveDistance(SolidQuery solid, Vec2 p, Vec2 d, double length) {
    if (!solid(p.x, p.y)) {
        return 0.0;
    }
    double a = 0;
    for (double s = 0.5; s <= length; s += 0.5) {
        if (!solid(p.x + d.x * s, p.y + d.y * s)) {
            double lo = a;
            double hi = s;
            for (int k = 0; k < 4; ++k) {
                const double m = (lo + hi) / 2;
                if (solid(p.x + d.x * m, p.y + d.y * m)) {
                    lo = m;
                } else {
                    hi = m;
                }
            }
            return hi;
        }
        a = s;
    }
    return std::nullopt;
}

std::optional<ArcHit> arcCast(SolidQuery solid, Vec2 c, double r, double a0, double sweep, double step) {
    const int n = std::max(1, static_cast<int>(std::ceil(std::abs(sweep) / step)));
    const double da = sweep / n;
    Vec2 a{c.x + r * std::cos(a0), c.y + r * std::sin(a0)};
    // Its start inside the level or behind it: the radius to it meets the level, and that is the hit.
    // From under a slab the arc would start over it and meet its top.
    {
        const Vec2 d{std::cos(a0), std::sin(a0)};
        if (const auto h = rayDistance(solid, c, d, r)) {
            if (*h > 0) {
                return ArcHit{{c.x + d.x * *h, c.y + d.y * *h}, d};
            }
            return std::nullopt;
        }
    }
    for (int k = 1; k <= n; ++k) {
        const double th = a0 + da * k;
        const Vec2 b{c.x + r * std::cos(th), c.y + r * std::sin(th)};
        const double chord = std::hypot(b.x - a.x, b.y - a.y);
        const Vec2 d{(b.x - a.x) / chord, (b.y - a.y) / chord};
        if (const auto h = rayDistance(solid, a, d, chord)) {
            return ArcHit{{a.x + d.x * *h, a.y + d.y * *h}, d};
        }
        a = b;
    }
    return std::nullopt;
}

} // namespace prkos::collision
