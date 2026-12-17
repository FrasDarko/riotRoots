#include "prkos/math/spring.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::math {

Spring springStep(Spring state, double target, double omega, double zeta, double dt, double referenceSpeed,
                  double feedForward) {
    const int steps = std::max(1, static_cast<int>(std::ceil(dt / 0.004)));
    const double h = dt / steps;
    for (int i = 0; i < steps; ++i) {
        state.v += (omega * omega * (target - state.x) - 2 * zeta * omega * (state.v - referenceSpeed) +
                    feedForward) *
                   h;
        state.x += state.v * h;
    }
    return state;
}

} // namespace prkos::math
