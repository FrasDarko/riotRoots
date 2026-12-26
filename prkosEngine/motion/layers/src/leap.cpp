#include "prkos/motion/layers/leap.hpp"

#include "prkos/math/easing.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::layers {
namespace {
/// So much of the way between two walls belongs to the one she leaves.
constexpr double leavingShare = 1. / 3;
} // namespace

void Leap::step(const LeapRules& rules, const LeapInput& in, double seconds) {
    before_ = progress_;
    if (in.pushedOff != 0) {
        from_ = in.pushedOff;
        progress_ = before_ = 0;
        other_ = !other_;
        const bool across = in.onto && in.onto->side == -from_;
        takes_ = across ? std::min(rules.seconds, (1 - leavingShare) * in.onto->seconds) : rules.seconds;
        side_ = across ? in.onto->side : 0; // (the one she leaves is still beside her)
        seconds_ = across ? in.onto->seconds : 0;
        return;
    } else if (in.holds) {
        from_ = 0;
    }
    if (from_ == 0) {
        takes_ = rules.seconds;
    }
    side_ = in.onto ? in.onto->side : 0;
    seconds_ = in.onto ? in.onto->seconds : 0;
    if (!in.onto) {
        progress_ = 0;
        return;
    }
    const auto by = [&](double left) {
        const double time = std::max(1e-6, takes_ - rules.doneBefore);
        return std::clamp(1 - (left - rules.doneBefore) / time, 0., 1.);
    };
    double wanted = by(in.onto->seconds);
    constexpr double tooLate = .5;
    if (wanted > progress_ + tooLate || in.onto->seconds <= 0) {
        // (beside it before she could turn: in time for sliding down it)
        wanted = std::max(progress_, by(in.onto->slidesSeconds));
    }
    const double most = rules.fastestPerSecond * seconds;
    progress_ += std::clamp(wanted - progress_, -most, most);
}

double Leap::yawDeg(double yawDeg) const {
    const double turned = leapTurn(progress_);
    return side_ > 0 ? std::min(yawDeg, -180 * turned) : std::max(yawDeg, -180 * (1 - turned));
}

double Leap::turned(double yawDeg) const {
    const double left = std::clamp(-yawDeg / 180, 0., 1.);
    return side_ > 0 ? left : 1 - left;
}

bool Leap::keepsBackTo(const LeapRules& rules, double yawDeg) const {
    return side_ != 0 && seconds_ < rules.keepsSeconds && turned(yawDeg) > .5;
}

double leapTurn(double progress) {
    return math::smoothstep(progress);
}

Shape leapShape(const Shapes& shapes, const LeapMoment& now) {
    // (of the two shapes the bat's arm is the one behind her)
    const Shape &faced = shapes[ShapeName::LeapFaced], &there = shapes[ShapeName::LeapReach];
    const double halfWay = 4 * now.turned * (1 - now.turned);
    Shape shape;
    if (now.wall >
        0) { // The free arm stays by the wall, the bat's away from it: half way round they are out.
        constexpr double out = 55;
        shape = between(faced, otherArmFirst(there), now.turned);
        shape.armSpread += out * halfWay;
        shape.forearmSpread += out * halfWay;
    } else { // The bat's arm comes round behind her, the free one before her, both close to her on the way.
        constexpr double down = 50;
        shape = between(faced, there, now.turned);
        for (double Shape::* part : {&Shape::batArm, &Shape::batForearm}) {
            shape.*part += down * halfWay;
        }
        for (double Shape::* part : {&Shape::freeArm, &Shape::freeForearm}) {
            shape.*part -= down * halfWay;
        }
    }
    return now.other ? otherLegFirst(shape) : shape;
}
} // namespace prkos::layers
