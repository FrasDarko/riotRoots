#include "landingPrediction.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace prkos::biped::detail {

std::optional<PredictedLanding> predictLanding(const LandingQuery& q) {
    const double g = q.g;
    const double hw = q.halfWidth;
    const double maxFall =
        q.maxFall != 0 && !std::isnan(q.maxFall) ? q.maxFall : std::numeric_limits<double>::infinity();
    const double dt = 1.0 / 120;
    if (!q.ground || !(g > 0)) {
        return std::nullopt;
    }
    const GroundQuery& ground = *q.ground;
    double x = q.x;
    double y = q.y;
    double vy = q.vy;
    bool path = q.vyPath.has_value();
    int step = 0;
    for (double t = 0; t < 3; t += dt) {
        // The physics' own vertical speed while its path gives one, then gravity.
        std::optional<double> pathVy;
        if (path) {
            pathVy = (*q.vyPath)(step++, dt);
            if (!pathVy) {
                path = false;
            }
        }
        const double vy1 = pathVy ? *pathVy : std::min(maxFall, vy + g * dt);
        const double y1 = y + vy1 * dt;
        const double x1 = x + q.vx * dt;
        if (vy1 > 0) {
            // The highest ground under the three points that the step passes through.
            double top = std::numeric_limits<double>::infinity();
            for (const double o : {-hw, 0.0, hw}) {
                const std::optional<double> gy = ground(x1 + o, y);
                if (gy && *gy >= y - 1e-6 && *gy <= y1) {
                    top = std::min(top, *gy);
                }
            }
            if (top < std::numeric_limits<double>::infinity()) {
                return PredictedLanding{
                    t + dt * std::max(0.0, std::min(1.0, (top - y) / std::max(1e-9, y1 - y))), x1, top};
            }
        }
        x = x1;
        y = y1;
        vy = vy1;
    }
    return std::nullopt;
}

} // namespace prkos::biped::detail
