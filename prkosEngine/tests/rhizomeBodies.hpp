/// @file
/// @brief Small shapes whose surfaces are known by heart, for the tests of what grows over them.
#pragma once
#include "prkos/rhizome/walk.hpp"
#include <cmath>
#include <numbers>

namespace prkos::rhizome {
/// A round bar along x, its knots on a circle; its section may change along it.
inline SweepPlan bar(double from, double to, int stations, double r0, double r1, int knots = 16,
                     bool ends = true) {
    SweepPlan plan;
    plan.tube = plan.smooth = true;
    for (int k = 0; k < stations; ++k) {
        const double f = double(k) / (stations - 1);
        const auto r = float(r0 + (r1 - r0) * f);
        plan.stations.push_back(
            {Point3::of({from + (to - from) * f, 0, 0}), {0, 1, 0}, {0, 0, 1}, {r, r, r}, 0});
    }
    const double step = 2 * std::numbers::pi / knots;
    for (int k = 0; k < knots; ++k) {
        const double a = -k * step; // this way round the normal points out
        // The slope a cubic needs to follow a circle through its knots.
        const double slope = 4 * std::tan(step / 4);
        plan.knots.push_back({{float(std::cos(a)), 0, 0},
                              {float(std::sin(a)), 0, 0},
                              {float(std::sin(a) * slope), 0, 0},
                              {float(-std::cos(a) * slope), 0, 0}});
    }
    if (!ends) {
        plan.first = plan.last = Closed::Unmodelled;
    }
    return plan;
}
/// A floor 4 x 3, a wall at its right end 5 high, a ceiling back over it.
inline std::shared_ptr<const Shape> room() {
    ShapeBuilder b;
    b.plane({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {4, 0}, {4, 3}, {0, 3}}}, {Role::Floor, u"room"});
    b.plane({{4, 0, 0}, {0, -1, 0}, {0, 0, 1}}, {{{0, 0}, {5, 0}, {5, 3}, {0, 3}}}, {Role::Wall, u"room"});
    b.plane({{4, -5, 0}, {-1, 0, 0}, {0, 0, 1}}, {{{0, 0}, {4, 0}, {4, 3}, {0, 3}}},
            {Role::Ceiling, u"room"});
    b.joinCoincident();
    return b.finish();
}
} // namespace prkos::rhizome
