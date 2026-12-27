#include "director/layers.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket::director {
namespace {
/// Follow `goal`, which moves at `speed`; a cut is there at once.
void follow(prkos::math::Spring& spring, double goal, double seconds, const Moment& now, double speed = 0) {
    spring = now.cut ? prkos::math::Spring{goal, speed}
                     : prkos::math::springStep(spring, goal, 2 / seconds, 1, now.step, speed);
}
/// 0 up to `from`, 1 from `full` on, softly between.
double ramp(double value, double from, double full) {
    const double t = std::clamp((value - from) / (full - from), 0., 1.);
    return t * t * (3 - 2 * t);
}
} // namespace

void SpeedWidth::apply(Framing& view, const Moment& now, const Tuning& tuning) {
    const auto& speed = now.subject.velocity;
    const double fast = std::max(ramp(std::abs(speed.x), tuning.runFrom, tuning.runFull),
                                 ramp(speed.y, tuning.fallFrom, tuning.fallFull));
    follow(play, now.playWidthM, tuning.wheelSeconds, now);
    follow(wider, tuning.more * fast, tuning.seconds, now);
    view.widthM = play.x * (1 + wider.x);
}

void Ground::apply(Framing& view, const Moment& now, const Tuning& tuning) {
    const Subject& her = now.subject;
    const double feet = her.feet.y, tall = view.heightM();
    double goal = feet, speed = 0;
    if (her.onGround || now.cut) {
        held = feet;
    } else {
        // Above the ground she left it waits; below it, or far above, it goes with her.
        held = std::clamp(held, feet, feet + tuning.hold * tall);
        goal = held;
        const bool lands = her.landing && her.landing->seconds <= tuning.fallSeconds;
        const double soon = lands ? her.landing->y : feet + her.velocity.y * tuning.fallSeconds;
        const double deepest = feet + tuning.fallReach * tall;
        if (lands && soon <= deepest) {
            goal = soon;
        } else if (her.velocity.y > 0 && soon > held) {
            goal = std::max(held, std::min(soon, deepest)); // a place that falls with her
            speed = goal > held ? her.velocity.y : 0;
        }
    }
    follow(height, goal, tuning.seconds, now, speed);
    view.centre.y = height.x;
}

void LookAhead::apply(Framing& view, const Moment& now, const Tuning& tuning) {
    const double along = now.subject.velocity.x;
    const double goal = tuning.share * view.widthM * std::clamp(along / tuning.fullSpeed, -1., 1.);
    follow(lead, goal, goal * lead.x < 0 ? tuning.turnSeconds : tuning.seconds, now);
    follow(place, now.subject.feet.x, tuning.followSeconds, now, along);
    view.centre.x = place.x + lead.x;
}

void Raise::apply(Framing& view, const Moment&, const Tuning& tuning) {
    view.centre.y -= (.5 - tuning.feet) * view.heightM();
}

void KeepInView::apply(Framing& view, const Moment& now, const Tuning& tuning) {
    const Subject& her = now.subject;
    const double wide = (.5 - tuning.side) * view.widthM, tall = view.heightM();
    view.centre.x = std::clamp(view.centre.x, her.feet.x - wide, her.feet.x + wide);
    // Her feet stay above the lower edge and her head below the upper one: that first, if not both can be.
    const double lowest = her.feet.y - her.heightM + (.5 - tuning.above) * tall;
    view.centre.y = std::min(std::max(view.centre.y, her.feet.y - (.5 - tuning.below) * tall), lowest);
}
} // namespace seedAndSprocket::director
