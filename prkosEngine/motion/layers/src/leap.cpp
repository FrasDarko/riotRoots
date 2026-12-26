#include "prkos/motion/layers/leap.hpp"

#include "prkos/math/easing.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::layers {

void Leap::step(const LeapRules& rules, const LeapInput& in, double seconds) {
    before_ = progress_;
    if (in.pushedOff != 0) {
        from_ = in.pushedOff;
        fromX_ = in.pushedX;
        progress_ = before_ = 0;
        on_ = false;
        other_ = !other_;
    } else if (in.holds) {
        from_ = 0;
    }
    if (from_ == 0 || !in.wallX) {
        on_ = false;
        return;
    }
    const double whole = std::abs(*in.wallX - fromX_), gone = std::abs(in.x - fromX_);
    const double wanted = whole > gone ? gone / whole : 1;
    if (on_ || in.pushedOff != 0) {
        const double by = rules.fastestPerSecond * seconds;
        progress_ += std::clamp(wanted - progress_, -by, by);
    } else { // (only now there is a wall ahead: she is where she is)
        progress_ = before_ = wanted;
    }
    on_ = true;
}

double Leap::yawDeg(const LeapRules& rules) const {
    const double turned = leapTurn(rules, progress_);
    return -180 * (from_ > 0 ? 1 - turned : turned);
}

double Leap::turnsToDeg(const LeapRules& rules) const {
    return (progress_ > rules.stretchFrom) == (from_ > 0) ? 0 : -180;
}

double Leap::turned(double yawDeg) const {
    const double left = std::clamp(-yawDeg / 180, 0., 1.);
    return from_ > 0 ? 1 - left : left;
}

double leapTurn(const LeapRules& rules, double progress) {
    return math::smoothstep((progress - rules.stretchFrom) /
                            std::max(1e-6, rules.reachFrom - rules.stretchFrom));
}

Shape leapShape(const LeapRules& rules, const Shapes& shapes, const LeapMoment& now) {
    const auto past = [&](double from) {
        return math::smoothstep((now.progress - from) / std::max(1e-6, rules.changes) + .5);
    };
    const Shape shape =
        between(between(shapes[ShapeName::LeapOff], shapes[ShapeName::LeapStretch], past(rules.stretchFrom)),
                between(shapes[ShapeName::LeapFaced], shapes[ShapeName::LeapReach], now.turned),
                past(rules.reachFrom));
    return now.other ? otherSideFirst(shape) : shape;
}
} // namespace prkos::layers
