#include "foothold.hpp"

#include "prkos/collision/surface.hpp"
#include "prkos/math/easing.hpp"

#include <array>
#include <cmath>
#include <limits>

namespace prkos::crawler::detail {

namespace {
using collision::SurfacePoint;

/// How a candidate was judged.
enum class Verdict {
    Taken,     ///< Good footing (the best so far, or a worse one).
    Refused,   ///< Not footing at all: an edge, facing away, too steep, on the wrong side.
    OutOfReach ///< Footing, but too near the hip or too far: look along the surface for better.
};

/// One search: the limits that follow from the leg, and the best candidate so far.
class Search {
public:
    Search(const Rig& rig, collision::SolidQuery solid, double clingDeg, const FootholdQuery& query)
        : rig_(rig), solid_(solid), query_(query) {
        const FootholdTuning& foot = rig.tuning.foothold;
        const double reach = foot.reach * legLength(rig);
        reachInProfile_ = std::sqrt(std::max(0.0, reach * reach - query.depth * query.depth));
        nearest_ = foot.near * legLength(rig);
        cosFace_ = std::cos(foot.faceDeg * degToRad);
        ankle_ = rig.ankleCm * unitsPerCm;
        const double fold = foldRadius(rig) + foldBand;
        foldSquared_ = fold * fold - query.depth * query.depth;
        cosCling_ = clingDeg < 180 ? std::cos(clingDeg * degToRad) : -2;
    }

    double reachInProfile() const {
        return reachInProfile_;
    }
    double nearest() const {
        return nearest_;
    }
    const std::optional<Foothold>& best() const {
        return best_;
    }

    /// The surface on the line through `from` along `out`, judged; where it is too near the hip or out
    /// of its reach (at a wall right before the hip the line from the hip met it under the hip, the leg
    /// folded), along the surface there, both ways, to where the leg is comfortable.
    void take(Vec2 from, Vec2 out, bool sight) {
        const std::optional<SurfacePoint> h =
            collision::surfaceAlong(solid_, {from.x + out.x * 0.5, from.y + out.y * 0.5}, out, 1.5, 2.5);
        if (judge(h, sight) != Verdict::OutOfReach) {
            return;
        }
        const Vec2 ts{-h->normal.y, h->normal.x};
        for (const double sg : {-1.0, 1.0}) {
            for (int k = 1; k <= 12; ++k) {
                const Vec2 c{h->point.x + ts.x * sg * k * 1.5 + h->normal.x,
                             h->point.y + ts.y * sg * k * 1.5 + h->normal.y};
                if (judge(collision::surfaceAlong(solid_, c, h->normal, 2.5, 3), sight) !=
                    Verdict::OutOfReach) {
                    break;
                }
            }
        }
    }

private:
    /// Nothing of the level between a and b, but for the last unit before b.
    bool clear(Vec2 a, Vec2 b) const {
        const Vec2 d = b - a;
        const double L = std::hypot(d.x, d.y);
        if (L < 1e-6) {
            return true;
        }
        const std::optional<double> r = collision::rayDistance(solid_, a, {d.x / L, d.y / L}, L);
        return !r || *r == 0 || *r > L - 1;
    }

    Verdict judge(const std::optional<SurfacePoint>& h, bool sight) {
        const Vec2 hip = query_.hip;
        if (!h || h->kink > 1 || math::dot(h->normal, query_.bodyUp) < cosFace_ || -h->normal.y < cosCling_) {
            return Verdict::Refused;
        }
        const double dh = std::hypot(h->point.x - hip.x, h->point.y - hip.y);
        if (dh > reachInProfile_ || dh < nearest_) {
            return Verdict::OutOfReach;
        }
        // Its ankle must be out of the folded leg's reach about the hip where the foot comes down (the
        // place is half a stance further on): a hind foot put up a stair's step under its hip folded
        // past its limit.
        if (query_.hipAtTouchdown) {
            const Vec2 hipT = *query_.hipAtTouchdown;
            const double ex = h->point.x + h->normal.x * ankle_ - hipT.x;
            const double ey = h->point.y + h->normal.y * ankle_ - hipT.y;
            if (ex * ex + ey * ey < foldSquared_) {
                return Verdict::OutOfReach;
            }
        }
        // On its leg's side of the hip: slid on past a stair's step, a hind foot was put before its hip.
        const Vec2 hs = query_.hipAtTouchdown.value_or(hip);
        if ((h->point.x - hs.x) * query_.out.x + (h->point.y - hs.y) * query_.out.y <
                -rig_.tuning.foothold.side * legLength(rig_) &&
            math::dot(h->normal, query_.out) < 0.5) {
            return Verdict::Refused;
        }
        const double c = std::hypot(h->point.x - query_.place.x, h->point.y - query_.place.y);
        if (c < bestDistance_ && (!sight || clear(hip, h->point))) {
            bestDistance_ = c;
            best_ = Foothold{h->point, h->normal};
        }
        return Verdict::Taken;
    }

    const Rig& rig_;
    collision::SolidQuery solid_;
    const FootholdQuery& query_;
    double reachInProfile_ = 0;
    double nearest_ = 0;
    double cosFace_ = 0;
    double ankle_ = 0;
    double foldSquared_ = 0;
    double cosCling_ = 0;
    std::optional<Foothold> best_;
    double bestDistance_ = std::numeric_limits<double>::infinity();
};
} // namespace

std::optional<Foothold> findFoothold(const Rig& rig, collision::SolidQuery solid, double clingDeg,
                                     const FootholdQuery& query) {
    const FootholdTuning& foot = rig.tuning.foothold;
    const Vec2 p = query.place;
    const Vec2 hip = query.hip;
    const Vec2 nB = query.bodyUp;
    Search search(rig, solid, clingDeg, query);

    // Under the place along the body's down, from `down0` of the ride height over it to `down1` under.
    {
        const double u0 = foot.down0 * rig.rideHeightCm * unitsPerCm;
        const Vec2 a{p.x + nB.x * u0, p.y + nB.y * u0};
        const Vec2 dn = negated(nB);
        if (!solid(a.x, a.y)) {
            const std::optional<double> r =
                collision::rayDistance(solid, a, dn, u0 + foot.down1 * rig.rideHeightCm * unitsPerCm);
            if (r) {
                search.take({a.x + dn.x * *r, a.y + dn.y * *r}, nB, true);
            }
        }
    }
    // Where the line from the hip to the place meets the level.
    {
        const Vec2 d = p - hip;
        const double length = std::hypot(d.x, d.y);
        const double L = length != 0 ? length : 1;
        const Vec2 u{d.x / L, d.y / L};
        const std::optional<double> r = collision::rayDistance(solid, hip, u, L);
        if (r && *r > 0.5) {
            search.take({hip.x + u.x * *r, hip.y + u.y * *r}, negated(u), true);
        }
    }
    if (search.best()) {
        return search.best();
    }

    // Round the arc at the place's distance from the hip; none there, at the leg's reach (up a thin
    // plate's end, the body risen past its top, the top lay in the front legs' reach but past the arc).
    const double rho0 = math::clamp(std::hypot(p.x - hip.x, p.y - hip.y), search.nearest() + 0.5,
                                    search.reachInProfile() - 0.5);
    const Vec2 dn = negated(nB);
    const double sg = query.out.x * dn.y - query.out.y * dn.x >= 0 ? 1 : -1;
    const double a0 = std::atan2(query.out.y, query.out.x) - sg * foot.arcUpDeg * degToRad;
    const bool second = rho0 < search.reachInProfile() - 2;
    const std::array<double, 2> radii{rho0, search.reachInProfile() - 0.5};
    for (std::size_t k = 0; k < (second ? 2U : 1U); ++k) {
        const std::optional<collision::ArcHit> h = collision::arcCast(
            solid, hip, radii[k], a0, sg * foot.arcSweepDeg * degToRad, foot.arcStepDeg * degToRad);
        if (h) {
            search.take(h->point, negated(h->direction), false);
        }
        if (search.best()) {
            break;
        }
    }
    return search.best();
}

} // namespace prkos::crawler::detail
