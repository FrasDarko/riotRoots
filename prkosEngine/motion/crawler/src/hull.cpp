#include "hull.hpp"

#include "prkos/collision/surface.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/motion/crawler/pose.hpp"

#include <cmath>
#include <limits>
#include <numbers>

namespace prkos::crawler::detail {

namespace {
// The case's outline, of its half length and half height (both with a margin of half a unit): the
// points kept out of the level.
constexpr std::array<Vec2, 12> hull{{{-1, -1},
                                     {-0.5, -1},
                                     {0, -1},
                                     {0.5, -1},
                                     {1, -1},
                                     {1, 0},
                                     {1, 1},
                                     {0.5, 1},
                                     {0, 1},
                                     {-0.5, 1},
                                     {-1, 1},
                                     {-1, 0}}};

// A closer outline for the rise over an edge: an edge between two of the hull's points went unseen.
constexpr std::array<Vec2, 40> fineHull = [] {
    std::array<Vec2, 40> points{};
    std::size_t n = 0;
    for (int k = 0; k <= 16; ++k) {
        const double u = -1 + k / 8.0;
        points[n++] = {u, -1};
        points[n++] = {u, 1};
    }
    for (const double u : {-1.0, 1.0}) {
        for (const double v : {-0.5, 0.0, 0.5}) {
            points[n++] = {u, v};
        }
    }
    return points;
}();

// The eight ways out of the level that are tried.
std::array<Vec2, 8> outDirections() {
    std::array<Vec2, 8> out;
    for (int k = 0; k < 8; ++k) {
        out[static_cast<std::size_t>(k)] = {std::cos(k * std::numbers::pi / 4),
                                            std::sin(k * std::numbers::pi / 4)};
    }
    return out;
}
} // namespace

std::optional<double> clearUp(const Rig& rig, collision::SolidQuery solid, Vec2 centre, double rollRad,
                              double most) {
    const double L2 = rig.bodyLengthCm / 2 * unitsPerCm + 0.5;
    const double H2 = rig.bodyHeightCm / 2 * unitsPerCm + 0.5;
    const BodyFrame frame = bodyFrame(rollRad);
    const Vec2 n = frame.up;
    const Vec2 t = frame.forward;
    const auto inside = [&](double e) {
        for (const Vec2& point : fineHull) {
            const double u = point.x;
            const double v = point.y;
            if (solid(centre.x + t.x * u * L2 + n.x * (v * H2 + e),
                      centre.y + t.y * u * L2 + n.y * (v * H2 + e))) {
                return true;
            }
        }
        return false;
    };
    if (!inside(0)) {
        return 0.0;
    }
    for (double e = 0.5; e <= most; e += 0.5) {
        if (!inside(e)) {
            double lo = e - 0.5;
            double hi = e;
            for (int k = 0; k < 4; ++k) {
                const double m = (lo + hi) / 2;
                if (inside(m)) {
                    lo = m;
                } else {
                    hi = m;
                }
            }
            return hi;
        }
    }
    return std::nullopt;
}

void pushCaseOut(const Rig& rig, collision::SolidQuery solid, Vec2& centre, double rollRad,
                 const CaseResponse& response) {
    static const std::array<Vec2, 8> out8 = outDirections();
    const double L2 = rig.bodyLengthCm / 2 * unitsPerCm + 0.5;
    const double H2 = rig.bodyHeightCm / 2 * unitsPerCm + 0.5;
    const BodyFrame frame = bodyFrame(rollRad);
    const Vec2 n = frame.up;
    const Vec2 t = frame.forward;

    for (int it = 0; it < 4; ++it) {
        bool found = false;
        double bestDepth = 0;
        Vec2 bestDirection;
        for (const Vec2& point : hull) {
            const double u = point.x;
            const double v = point.y;
            const Vec2 p{centre.x + t.x * u * L2 + n.x * v * H2, centre.y + t.y * u * L2 + n.y * v * H2};
            if (!solid(p.x, p.y)) {
                continue;
            }
            // Out along the surface's normal where it is nearest: the shortest way of eight, then the
            // normal there. (A corner's diagonal tied with the way straight out and pushed the body
            // down a wall.)
            double dm = std::numeric_limits<double>::infinity();
            const Vec2* dd = nullptr;
            for (const Vec2& d : out8) {
                const std::optional<double> r = collision::leaveDistance(solid, p, d, 6);
                if (r && *r < dm) {
                    dm = *r;
                    dd = &d;
                }
            }
            if (dd == nullptr) {
                continue;
            }
            const std::optional<collision::SurfacePoint> h = collision::surfaceAlong(
                solid, {p.x + dd->x * (dm + 0.3), p.y + dd->y * (dm + 0.3)}, *dd, 1, 2);
            const Vec2 nr = h ? h->normal : *dd;
            const std::optional<double> r = collision::leaveDistance(solid, p, nr, 6);
            const double depth = r ? *r : dm;
            const Vec2 direction = r ? nr : *dd;
            if (!found || depth > bestDepth) {
                found = true;
                bestDepth = depth;
                bestDirection = direction;
            }
        }
        if (!found) {
            return;
        }
        centre.x += bestDirection.x * (bestDepth + 0.05);
        centre.y += bestDirection.y * (bestDepth + 0.05);
        if (response.contacts != nullptr && response.contacts->count < Contacts::capacity) {
            response.contacts->directions[response.contacts->count++] = bestDirection;
        }
        if (response.resting != nullptr && bestDirection.y < -0.5) {
            *response.resting = true;
        }
        // No speed into it.
        for (Vec2* velocity : response.velocities) {
            if (velocity == nullptr) {
                continue;
            }
            const double k = math::dot(*velocity, bestDirection);
            if (k < 0) {
                velocity->x -= bestDirection.x * k;
                velocity->y -= bestDirection.y * k;
            }
        }
    }
}

FittedPose fitPose(const Rig& rig, const math::RigidFit2& fit, Vec2 meanNormal, double rollFrom,
                   Vec2 centre) {
    const double footX = std::abs(rig.legs[0].neutral.x) * unitsPerCm;
    const double k0 = footX * footX;
    const double wF = math::smoothstep(fit.strength / (0.5 * k0));
    const Vec2 uf = bodyFrame(-fit.angleRad).up;
    const Vec2 up{wF * uf.x + (1.35 - wF) * meanNormal.x, wF * uf.y + (1.35 - wF) * meanNormal.y};
    const double a = std::hypot(up.x, up.y) > 0.2
                         ? rollFrom + math::wrapPi(std::atan2(-up.x, -up.y) - rollFrom)
                         : rollFrom;
    // The fit's place of the body's centre at that roll, and how far the centre is from it along the up.
    const double cb = std::cos(-a);
    const double sb = std::sin(-a);
    const Vec2 fc{fit.destinationCentroid.x - (cb * fit.sourceCentroid.x - sb * fit.sourceCentroid.y),
                  fit.destinationCentroid.y - (sb * fit.sourceCentroid.x + cb * fit.sourceCentroid.y)};
    const Vec2 nf = bodyFrame(a).up;
    const double e = math::dot({fc.x - centre.x, fc.y - centre.y}, nf);
    return {a, {nf.x * e, nf.y * e}};
}

} // namespace prkos::crawler::detail
