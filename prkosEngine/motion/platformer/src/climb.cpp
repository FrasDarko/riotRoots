// The climb as an animation asks about it and reports to it (see step.hpp).
#include "ground.hpp"

#include <cmath>
#include <numbers>

namespace prkos::platformer {

bool climbAtFeet(const Body& body, const Params& params, collision::SolidQuery solid) {
    if (!body.climb) {
        return false;
    }
    const int s = body.climb->side;
    const double x = body.position.x;
    const auto ahead = detail::riseDeg(solid, x + 2 * s, x + 7 * s, body.position.y);
    const auto under = detail::riseDeg(solid, x - 4 * s, x + 4 * s, body.position.y);
    return (ahead && *ahead >= params.climbMinDeg) || (under && *under >= params.climbMinDeg);
}

bool climbTopAtHands(const Body& body, const Params& params, collision::SolidQuery solid) {
    if (!body.climb) {
        return false;
    }
    const int s = body.climb->side;
    const double x = body.position.x;
    const auto a = detail::riseDeg(solid, x + 8 * s, x + 14 * s, body.position.y);
    return !a || *a < params.climbMinDeg;
}

double ClimbCycle::ahead(const ClimbRhythm& rhythm, double fromPhase, double phaseSpan) const {
    return phaseSpan + (rhythm.ahead(fromPhase, phaseSpan) - phaseSpan) * climbShare;
}

double ClimbCycle::phaseAt(const ClimbRhythm& rhythm, double share) const {
    double lo = 0;
    double hi = 1;
    for (int i = 0; i < 30; ++i) {
        const double mid = (lo + hi) / 2;
        if (ahead(rhythm, 0, mid) < share) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return (lo + hi) / 2;
}

double ClimbCycle::push(const ClimbRhythm& rhythm, double atPhase) const {
    return rhythm.push(atPhase) * climbShare;
}

std::optional<ClimbCycle> climbCycle(const Body& body, const Model& model, WalkCycleQuery walkCycle,
                                     std::optional<double> phase) {
    if (!body.climb || !body.climbBaseSpeed) {
        return std::nullopt;
    }
    const detail::ClimbRate c = detail::climbRate(body, model, walkCycle);
    const double phi = phase ? *phase : body.climbPhase;
    return ClimbCycle{phi - std::floor(phi), c.lengthCm, c.frequency, c.speed, c.duty, c.climbShare};
}

void reportClimbPose(Body& body, const ClimbPose& pose) {
    body.climbLegRoomTargetCm = pose.legRoomCm;
    if (body.climb && pose.climbShare) {
        body.climbShare = *pose.climbShare;
        body.climbGroundAngleDeg = pose.groundAngleDeg;
    }
}

std::optional<ClimbChartPoint> climbChartPoint(const Body& body, double phase) {
    if (!body.climb || !body.climbBaseSpeed) {
        return std::nullopt;
    }
    return ClimbChartPoint{phase, std::abs(body.velocity.x) /
                                      std::cos(body.climb->angleDeg * std::numbers::pi / 180) /
                                      unitsPerMetre};
}

} // namespace prkos::platformer
