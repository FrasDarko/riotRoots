#include "prkos/motion/biped/crouch.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/motion/biped/brake.hpp"

#include <cmath>

namespace prkos::biped {

Tuning::Crouch crouchShape(const Tuning& tuning) {
    Tuning::Crouch c = tuning.crouch;
    const double d = c.depth;
    c.lean *= d;
    c.drop *= d;
    c.ahead *= d;
    c.elbow *= d;
    c.dfMax *= d;
    return c;
}

std::optional<Absorption> brakeAt(const Tuning& tuning, double tSeconds, double speedMs) {
    const Tuning::Brake& b = tuning.brake;
    const double t = tSeconds;
    const double a = std::max(0.0, std::min(1.0, (speedMs - b.vFrom) / (b.vFull - b.vFrom)));
    if (!(a > 0) || t > b.end) {
        return std::nullopt;
    }
    // A fast rise, then an exponential recovery that the last 40 % of the window fade out.
    const double k = t < b.rise ? math::smoothstep(t / b.rise)
                                : std::exp(-(t - b.rise) / b.tau) *
                                      (1 - math::smoothstep((t - b.end * 0.6) / (b.end * 0.4)));
    return Absorption{b.drop * a * k, b.back * a * k, b.lean * a * k};
}

} // namespace prkos::biped
