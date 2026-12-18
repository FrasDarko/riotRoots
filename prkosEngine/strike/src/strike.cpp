#include "prkos/strike/strike.hpp"

#include "prkos/math/easing.hpp"

#include <cmath>

namespace prkos::strike {
namespace {
using math::Vec2;

// The striker at one instant of the step, drawn: its base A and the way d to its tip, with the depths
// of both ends.
struct Drawn {
    double ax, ay, dx, dy, za, zb;
};

struct Picture {
    Vec2 a0, b0, a1, b1;
};

Picture picture(const Striker& s) {
    const math::ObliqueProjection& view = s.projection;
    return {view.project(s.start.base), view.project(s.start.tip), view.project(s.end.base),
            view.project(s.end.tip)};
}

Drawn at(const Striker& s, const Picture& p, double u) {
    const double ax = p.a0.x + (p.a1.x - p.a0.x) * u;
    const double ay = p.a0.y + (p.a1.y - p.a0.y) * u;
    const double dx = p.b0.x + (p.b1.x - p.b0.x) * u - ax;
    const double dy = p.b0.y + (p.b1.y - p.b0.y) * u - ay;
    const double za = s.start.base.z + (s.end.base.z - s.start.base.z) * u;
    const double zb = s.start.tip.z + (s.end.tip.z - s.start.tip.z) * u;
    return {ax, ay, dx, dy, za, zb};
}

// The parameters s (on the segment a + d s) and t (on c + e t) of the nearest points of two segments,
// both in [0, 1] (Ericson 2005, 5.1.9).
void nearestOnSegments(Vec2 a, Vec2 d, Vec2 c, Vec2 e, double& s, double& t) {
    const double eps = 1e-12;
    const Vec2 r = a - c;
    const double aa = math::dot(d, d);
    const double ee = math::dot(e, e);
    const double f = math::dot(e, r);
    if (aa <= eps && ee <= eps) {
        s = t = 0;
        return;
    }
    if (aa <= eps) {
        s = 0;
        t = math::clamp(f / ee, 0, 1);
        return;
    }
    const double cc = math::dot(d, r);
    if (ee <= eps) {
        t = 0;
        s = math::clamp(-cc / aa, 0, 1);
        return;
    }
    const double b = math::dot(d, e);
    const double denominator = aa * ee - b * b;
    s = denominator != 0 ? math::clamp((b * f - cc * ee) / denominator, 0, 1) : 0;
    t = (b * s + f) / ee;
    if (t < 0) {
        t = 0;
        s = math::clamp(-cc / aa, 0, 1);
    } else if (t > 1) {
        t = 1;
        s = math::clamp((b - cc) / aa, 0, 1);
    }
}

Contact report(const Striker& s, const Picture& p, const Target& target, double u, double k, Vec2 point,
               Vec2 strikerPoint, double depth) {
    Contact c;
    c.id = target.id;
    c.fraction = u;
    c.along = k;
    c.targetPoint = point;
    c.strikerPoint = strikerPoint;
    c.depth = depth;
    if (s.stepSeconds > 0) {
        // The same point of the striker at the step's two ends.
        const Vec2 from = p.a0 + (p.b0 - p.a0) * k;
        const Vec2 to = p.a1 + (p.b1 - p.a1) * k;
        c.strikerVelocity = (to - from) * (1 / s.stepSeconds);
    }
    const Vec2 gap = point - strikerPoint;
    c.distance = math::length(gap);
    if (c.distance > 1e-12) {
        c.normal = gap * (1 / c.distance);
    } else if (const double v = math::length(c.strikerVelocity); v > 1e-12) {
        c.normal = c.strikerVelocity * (1 / v);
    } else {
        c.normal = {0, -1};
    }
    c.closingSpeed = math::dot(c.strikerVelocity - target.velocity, c.normal);
    return c;
}

} // namespace

std::optional<Contact> firstContact(const Striker& striker, const Target& target, int instants) {
    const int n = instants < 2 ? 2 : instants;
    const Picture p = picture(striker);
    const double rad = striker.radius + target.radius;
    for (int i = 0; i < n; ++i) {
        const double u = static_cast<double>(i) / (n - 1);
        const Drawn d = at(striker, p, u);
        // The target at this instant.
        const double bx = target.start.x + (target.end.x - target.start.x) * u;
        const double by = target.start.y + (target.end.y - target.start.y) * u;
        double k = 0;
        Vec2 point{bx, by};
        if (target.shape == TargetShape::Round) {
            // The striker's point nearest the centre.
            const double length2 = d.dx * d.dx + d.dy * d.dy;
            k = length2 > 1e-9 ? math::clamp(((bx - d.ax) * d.dx + (by - d.ay) * d.dy) / length2, 0, 1) : 0;
        } else {
            double t = 0;
            nearestOnSegments({d.ax, d.ay}, {d.dx, d.dy}, {bx, by}, target.axis, k, t);
            point = Vec2{bx, by} + target.axis * t;
        }
        const double sx = d.ax + d.dx * k;
        const double sy = d.ay + d.dy * k;
        if (std::hypot(sx - point.x, sy - point.y) > rad) {
            continue;
        }
        const double depth = d.za + (d.zb - d.za) * k;
        if (!(depth >= target.depthMin && depth <= target.depthMax)) {
            continue;
        }
        return report(striker, p, target, u, k, point, {sx, sy}, depth);
    }
    return std::nullopt;
}

std::size_t findContacts(const Striker& striker, std::span<const Target> targets, std::span<Contact> out,
                         int instants) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < targets.size() && count < out.size(); ++i) {
        if (std::optional<Contact> c = firstContact(striker, targets[i], instants)) {
            c->target = i;
            out[count++] = *c;
        }
    }
    return count;
}

} // namespace prkos::strike
