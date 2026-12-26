#include "prkos/motion/layers/batArc.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::layers {
namespace {
struct Name {
    std::string_view key, label;
};
constexpr std::array<Name, aimCount> names{
    {{"flat", "Straight ahead"}, {"down", "Aimed down"}, {"up", "Aimed up"}}};

/// The slope at a key: none where the value turns round, else between the two sides' own (Fritsch and
/// Carlson: a curve through the keys that does not go past them).
double slopeAt(double before, double after, double slopeBefore, double slopeAfter) {
    if (slopeBefore * slopeAfter <= 0) {
        return 0;
    }
    const double a = 2 * after + before, b = after + 2 * before;
    return (a + b) / (a / slopeBefore + b / slopeAfter);
}
} // namespace

std::string_view nameOf(Aim aim) {
    return names[static_cast<std::size_t>(aim)].key;
}
std::string_view labelOf(Aim aim) {
    return names[static_cast<std::size_t>(aim)].label;
}

BatArcs::BatArcs() {
    (*this)[Aim::Flat] = {{{-140, {150, 118, 212}},
                           {-55, {138, 112, 196}},
                           {0, {2, 4, 3}},
                           {45, {-45, -75, -65}},
                           {130, {-62, -150, -214}}}};
    (*this)[Aim::Down] = {{{-140, {112, 102, 172}},
                           {-55, {98, 92, 128}},
                           {0, {-36, -39, -41}},
                           {50, {-75, -95, -110}},
                           {130, {-92, -130, -172}}}};
    (*this)[Aim::Up] = {{{-140, {-158, -165, -170}},
                         {-55, {-120, -110, -128}},
                         {0, {38, 40, 42}},
                         {45, {78, 92, 108}},
                         {130, {108, 140, 192}}}};
}

ArcAngles arcAt(const BatArc& arc, double seconds) {
    const double ms = std::clamp(seconds * 1000, arc.front().ms, arc.back().ms);
    std::size_t i = 0;
    while (i + 2 < arc.size() && ms > arc[i + 1].ms) {
        ++i;
    }
    const double h = std::max(1e-9, arc[i + 1].ms - arc[i].ms), u = (ms - arc[i].ms) / h;
    const auto at = [&](double ArcAngles::* member) {
        const auto value = [&](std::size_t k) { return arc[k].angles.*member; };
        const auto width = [&](std::size_t k) { return std::max(1e-9, arc[k + 1].ms - arc[k].ms); };
        const auto rise = [&](std::size_t k) { return (value(k + 1) - value(k)) / width(k); };
        const auto slope = [&](std::size_t k) {
            return k == 0 || k + 1 == arc.size() ? 0. : slopeAt(width(k - 1), width(k), rise(k - 1), rise(k));
        };
        const double v = 1 - u;
        return v * v * (1 + 2 * u) * value(i) + u * u * (3 - 2 * u) * value(i + 1) +
               h * u * v * (v * slope(i) - u * slope(i + 1));
    };
    return {at(&ArcAngles::upperArm), at(&ArcAngles::forearm), at(&ArcAngles::bat)};
}

math::Vec2 directionOf(double deg, int side) {
    const double a = deg * std::numbers::pi / 180;
    return {std::cos(a) * side, -std::sin(a)};
}
} // namespace prkos::layers
