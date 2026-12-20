#include "prkos/sokrat/viewPath.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::sokrat {
namespace {
/// From 0 to 1 over [0, 1], at rest and without acceleration at both ends.
double even(double t) {
    t = std::clamp(t, 0., 1.);
    return t * t * t * (10 + t * (6 * t - 15));
}
/// What a start at speed 1 adds to a way that starts at rest, over [0, 1]: from 0 back to 0, at rest there.
double swing(double t) {
    t = std::clamp(t, 0., 1.);
    return t * (1 + t * t * (-6 + t * (8 - 3 * t)));
}
/// 0 at both ends and 1 halfway.
double hill(double t) {
    return even(2 * t) * even(2 * (1 - t));
}
/// On a way that zooms out by this factor or more the centre waits for that at the start and the end, so long
/// as a share of the way.
constexpr double wideFactor = 2, longestWait = .1;
} // namespace

void ViewPath::begin(const PathView& from, const PathView& rate, const PathView& to) {
    start = from;
    speed = rate;
    const double dx = std::abs(to.x - from.x), dy = std::abs(to.y - from.y);
    const double wider = std::max(from.width, to.width);
    // as wide as both places need, halfway, where the view is in the middle between them
    const double both = std::min(std::max(dx, dy * tuned.aspect) * tuned.margin, tuned.widest);
    const double top = std::max(wider, both);
    takes = tuned.shortest + tuned.perDoubling * std::log2(top / std::sqrt(from.width * to.width)) +
            tuned.perWidth * std::hypot(dx, dy * tuned.aspect) / top;
    takes = left = std::min(takes, std::max(tuned.shortest, tuned.longest));
    settling = std::min(takes, tuned.settles);
    rise = 0;
    if (both > wider) {
        const double without = (std::log(from.width) + std::log(to.width)) / 2 +
                               rate.width * settling * swing(takes / 2 / settling);
        rise = std::max(0., std::log(both) - without);
    }
    waits = longestWait * std::min(1., rise / std::log(wideFactor));
}

PathView ViewPath::settle(const PathView& from, const PathView& rate) {
    start = from;
    speed = rate;
    takes = left = settling = tuned.settles;
    rise = waits = 0;
    const double further = takes / 2; // (so far its speed never rises: it is 1 - 3 t^2 + 2 t^3 of the first)
    return {from.x + rate.x * further, from.y + rate.y * further,
            from.width * std::exp(rate.width * further)};
}

void ViewPath::advance(double seconds) {
    left = std::max(0., left - seconds);
}

PathView ViewPath::after(double seconds, const PathView& to) const {
    const double rest = left - seconds;
    if (rest <= 0) {
        return to;
    }
    const double passed = takes - rest, t = passed / takes;
    const double go = even((t - waits) / (1 - 2 * waits)), drift = settling * swing(passed / settling);
    const double from = std::log(start.width), goal = std::log(to.width);
    const double width = from + (goal - from) * even(t) + speed.width * drift + rise * hill(t);
    return {start.x + (to.x - start.x) * go + speed.x * drift,
            start.y + (to.y - start.y) * go + speed.y * drift,
            std::min(std::exp(width), std::max({tuned.widest, start.width, to.width}))};
}
} // namespace prkos::sokrat
