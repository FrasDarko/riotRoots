#include "prkos/motion/platformer/model.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::platformer {

JumpSummary jumpSummary(const Model& model) {
    const Params& PL = model.params;
    const JumpCurves& J = model.jumpCurves;
    const double g = PL.gravity / unitsPerMetre;
    const JumpFlight hold = J.simulate(JumpKind::Jump, std::nullopt, 1);
    const JumpFlight tap = J.simulate(JumpKind::Jump, 0.0, PL.releaseKeeps);
    const JumpFlight dbl = J.simulate(JumpKind::Double, std::nullopt, 1);
    // A landing's equivalent drop: the real height (g = 9.81 m/s^2) with the same fall time under the
    // body's gravity, for a landing speed capped at the fastest fall.
    const auto equivalentDrop = [&](double landingSpeed) {
        const double vl = std::min(PL.maxFallSpeed / unitsPerMetre, landingSpeed);
        return 4.905 * (vl / g) * (vl / g);
    };
    JumpSummary s{};
    s.tapApexMetres = tap.apexMetres;
    s.heldApexMetres = hold.apexMetres;
    s.doubleApexMetres = dbl.apexMetres;
    s.landingDropMetres = equivalentDrop(hold.landingSpeed);
    // A double jump at the jump's apex lands from both heights: its own curve's speed, and the fall
    // through the jump's height under gravity.
    s.doubleLandingDropMetres =
        equivalentDrop(std::sqrt(dbl.landingSpeed * dbl.landingSpeed + 2 * g * hold.apexMetres));
    s.landingRolls = s.landingDropMetres >= PL.rollFromDropMetres;
    s.doubleLandingRolls = s.doubleLandingDropMetres >= PL.rollFromDropMetres;
    return s;
}

} // namespace prkos::platformer
