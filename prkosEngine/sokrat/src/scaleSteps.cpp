#include "prkos/sokrat/scaleSteps.hpp"

#include <cmath>

namespace prkos::sokrat {
namespace {
/// Two steps of the ladder halve the scale.
constexpr double perDoubling = 2;
/// Zooming in, a step is kept so much beyond the next one: not back and forth about it.
constexpr double beyond = 1.15;
/// A scale that changes by no more than so much from frame to frame only drifts, and one that is off by no
/// more than so much looks the same.
constexpr double drifts = 2e-4, looksSame = 5e-3;
/// Where zooming turns round it hardly changes for a frame or two as well: so many have to follow each other.
constexpr int driftsFor = 8;
/// The end of an easing has the same scale in two frames, and then one that differs in its last digit: so
/// many the same ones in a row are a rest.
constexpr int restsFor = 8;
} // namespace

double ScaleSteps::follow(double wanted) {
    const bool first = last <= 0;
    rested = wanted == last ? rested + 1 : 0;
    drifted = std::abs(wanted - last) <= drifts * last ? drifted + 1 : 0;
    last = wanted;
    if (first || rested >= restsFor) {
        return used = wanted;
    }
    if (std::abs(used - wanted) <= looksSame * wanted) {
        return used;
    }
    if (drifted >= driftsFor) {
        return used = wanted;
    }
    const double step = std::exp2(1 / perDoubling);
    if (used > wanted || used * step * beyond < wanted) {
        // (the ladder's next one below; the exact powers so that every way to a step gives the same number)
        used = std::exp2(std::floor(std::log2(wanted) * perDoubling) / perDoubling);
        if (used > wanted) {
            used = wanted; // (rounding)
        }
    }
    return used;
}
} // namespace prkos::sokrat
