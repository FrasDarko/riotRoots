#include "prkos/sokrat/lightSteps.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::sokrat {
std::array<double, 2> shadowOffset(const LightWay& way, double depth) {
    const double nearer = std::abs(way.step[2]);
    // compared without dividing: a light level with the screen never comes nearer, and its ray ends first
    const double along = depth < nearer * way.reach ? depth / nearer : way.reach;
    return {-way.step[0] * along, -way.step[1] * along};
}

bool LightSteps::follow(const LightWay& now, double pixelsPerUnit) {
    if (!held) {
        held = now;
        shift = 0;
        return true;
    }
    const auto before = shadowOffset(*held, limits.depth), after = shadowOffset(now, limits.depth);
    const double pixels = std::hypot(after[0] - before[0], after[1] - before[1]) * pixelsPerUnit;
    const auto& a = held->step;
    const auto& b = now.step;
    const double across = std::hypot(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
                                     a[0] * b[1] - a[1] * b[0]),
                 along = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    const double degrees = std::atan2(across, along) * 180 / std::numbers::pi;
    if (pixels < limits.pixels && degrees < limits.degrees && held->reach == now.reach) {
        return false;
    }
    held = now;
    shift = pixels;
    return true;
}
} // namespace prkos::sokrat
