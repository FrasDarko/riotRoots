#include "prkos/geometry/daylight.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace prkos::geometry {
namespace {
std::uint8_t byte(double v) {
    return std::uint8_t(std::lround(std::clamp(v, 0., 1.) * 255));
}
} // namespace

DaylightSample Daylight::at(WorldPoint point) const {
    if (width < 2 || height < 2) {
        return {};
    }
    const double fx = (point.x - corner.x) / cell, fy = (point.y - corner.y) / cell;
    if (!(fx >= 0 && fy >= 0 && fx <= width - 1 && fy <= height - 1)) {
        return {};
    }
    const int i = std::min(int(fx), width - 2), j = std::min(int(fy), height - 2);
    const double tx = fx - i, ty = fy - j;
    DaylightSample s;
    const std::array<double*, 3> channels{&s.sky, &s.sun, &s.day};
    for (size_t channel = 0; channel < channels.size(); ++channel) {
        const auto v = [&](int a, int b) {
            return light[4 * (size_t(b) * size_t(width) + size_t(a)) + channel] / 255.;
        };
        const double top = v(i, j) + (v(i + 1, j) - v(i, j)) * tx;
        const double bottom = v(i, j + 1) + (v(i + 1, j + 1) - v(i, j + 1)) * tx;
        *channels[channel] = top + (bottom - top) * ty;
    }
    return s;
}

Daylight sampleDaylight(const std::function<DaylightSample(WorldPoint)>& light, std::span<const Bounds> areas,
                        const DaylightRules& rules) {
    constexpr double inf = std::numeric_limits<double>::infinity();
    Daylight out;
    Bounds box{inf, -inf, inf, -inf};
    for (const Bounds& b : areas) {
        box = {std::min(box.left, b.left), std::max(box.right, b.right), std::min(box.top, b.top),
               std::max(box.bottom, b.bottom)};
    }
    const double c = rules.cell, margin = rules.margin;
    if (!(box.left <= box.right && box.top <= box.bottom) || !(c > 0)) {
        return out;
    }
    // The lattice, its nodes on whole multiples of the cell, so that an edit elsewhere does not move them.
    out.corner = {std::floor((box.left - margin) / c) * c, std::floor((box.top - margin) / c) * c};
    out.cell = c;
    out.width = int(std::ceil((box.right + margin - out.corner.x) / c)) + 1;
    out.height = int(std::ceil((box.bottom + margin - out.corner.y) / c)) + 1;
    const size_t count = size_t(out.width) * size_t(out.height);
    out.light.assign(4 * count, 255);
    std::vector<bool> sampled(count);
    for (const Bounds& b : areas) {
        // the nodes from the first at or after the area's left and top to the last at or before its right
        // and bottom, its margin included
        const int i0 = std::max(0, int(std::ceil((b.left - margin - out.corner.x) / c)));
        const int i1 = std::min(out.width - 1, int(std::floor((b.right + margin - out.corner.x) / c)));
        const int j0 = std::max(0, int(std::ceil((b.top - margin - out.corner.y) / c)));
        const int j1 = std::min(out.height - 1, int(std::floor((b.bottom + margin - out.corner.y) / c)));
        for (int j = j0; j <= j1; ++j) {
            for (int i = i0; i <= i1; ++i) {
                const size_t k = size_t(j) * size_t(out.width) + size_t(i);
                if (!sampled[k]) {
                    sampled[k] = true;
                    const DaylightSample s = light({out.corner.x + i * c, out.corner.y + j * c});
                    out.light[4 * k] = byte(s.sky);
                    out.light[4 * k + 1] = byte(s.sun);
                    out.light[4 * k + 2] = byte(s.day);
                }
            }
        }
    }
    return out;
}
} // namespace prkos::geometry
