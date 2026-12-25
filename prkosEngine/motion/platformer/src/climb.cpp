// The climb as an animation asks about it and reports to it (see step.hpp).
#include "ground.hpp"

#include <cmath>

namespace prkos::platformer {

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

} // namespace prkos::platformer
