#include "play/barrelSweep.hpp"

#include "prkos/math/easing.hpp"
#include "prkos/motion/platformer/step.hpp"
#include "prkos/strike/strike.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket::play {
using prkos::math::Vec2;
namespace biped = prkos::biped;

BarrelSweep::BarrelSweep(const biped::Body& rig, const biped::SwingTuning& swing,
                         const biped::StrikePlan& plan, const BarrelMoment& from, const BarrelMoment& to,
                         const prkos::math::ObliqueProjection& projection)
    : projection_(projection) {
    const double steps = (to.seconds - from.seconds) / prkos::platformer::fixedStepSeconds;
    pieces_ = std::clamp(int(std::ceil(steps - 1e-6)), 1, most);
    for (int i = 0; i <= pieces_; ++i) {
        const double share = double(i) / pieces_;
        biped::SwingFrame frame = to.frame;
        frame.C0 = prkos::math::lerp(from.frame.C0, to.frame.C0, share);
        frame.Rh = prkos::math::slerp(from.frame.Rh, to.frame.Rh, share);
        frame.v = prkos::math::lerp(from.frame.v, to.frame.v, share);
        bats_[std::size_t(i)] =
            biped::swingPlanBat(rig, swing, plan, prkos::math::lerp(from.seconds, to.seconds, share), frame);
    }
}

std::optional<Vec2> BarrelSweep::meets(Vec2 start, Vec2 end, double radius) const {
    for (int i = 0; i < pieces_; ++i) {
        const biped::SwingBatPlan &a = bats_[std::size_t(i)], &b = bats_[std::size_t(i) + 1];
        if (!b.active) {
            continue;
        }
        const prkos::strike::Striker bat{{a.a, a.b}, {b.a, b.b}, 0, 0, projection_};
        prkos::strike::Target disc;
        disc.start = start + (end - start) * (double(i) / pieces_);
        disc.end = start + (end - start) * (double(i + 1) / pieces_);
        disc.radius = radius;
        if (const auto contact = prkos::strike::firstContact(bat, disc)) {
            return contact->targetPoint;
        }
    }
    return {};
}

} // namespace seedAndSprocket::play
