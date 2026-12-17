#include "enclosure.hpp"
#include "prkos/procgen/architecture/roomBoundary.hpp"
#include <algorithm>
#include <cmath>

namespace prkos::architecture {
double roomThickness(double specified, double span, bool vertical, bool partition) {
    if (specified > 0.) {
        return specified;
    }
    if (vertical) {
        return partition ? .18 : std::clamp(.16 + .035 * span, .22, .65);
    }
    return std::clamp(.16 + .014 * span, .19, .54);
}
Ring floorProfile(const RoomShape& shape, Bounds b) {
    // A flat floor needs only its ends. A walking line the designer gave it rises to the right by
    // floorRiseM and in the middle by floorBowM, a quadratic crown, never more than a third of the
    // room's height.
    const double limit = .32 * (b.bottom - b.top);
    const int steps = std::abs(shape.floorBowM) > .001 ? 16 : 1;
    Ring line;
    for (int i = 0; i <= steps; ++i) {
        const double t = double(i) / steps;
        const double offset =
            std::clamp(shape.floorRiseM * t + 4. * shape.floorBowM * t * (1. - t), -limit, limit);
        line.push_back({std::lerp(b.left, b.right, t), b.bottom - offset});
    }
    return line;
}

std::optional<double> crossCoordinate(const Ring& line, bool vertical, double station) {
    if (!vertical) {
        return sampleSurface(line, station);
    }
    if (line.empty() || station < line.front().y || station > line.back().y) {
        return {};
    }
    const auto found = std::ranges::lower_bound(line, station, {}, &WorldPoint::y);
    if (found->y == station) {
        return found->x;
    }
    auto prev = std::prev(found);
    return std::lerp(prev->x, found->x, (station - prev->y) / (found->y - prev->y));
}
Ring profileSpan(const Ring& line, bool vertical, double low, double high) {
    Ring result;
    auto station = [vertical](WorldPoint p) { return vertical ? p.y : p.x; };
    for (size_t i = 1; i < line.size(); ++i) {
        const auto a = line[i - 1], b = line[i];
        const double l = std::max(low, station(a)), r = std::min(high, station(b));
        if (r - l <= 1e-8) {
            continue;
        }
        auto point = [&](double value) {
            const double t = (value - station(a)) / (station(b) - station(a));
            return WorldPoint{std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)};
        };
        if (result.empty()) {
            result.push_back(point(l));
        }
        result.push_back(point(r));
    }
    return result;
}
Ring plateOutline(const Ring& line, std::string_view side, double thickness, Bounds room) {
    if (line.size() < 2) {
        return {};
    }
    const bool vertical = side == "left" || side == "right";
    Ring outer;
    for (auto p : line) {
        // Thicken the outer load path at the sill. The usable interior and authored tread stay exact.
        const double t = std::clamp((p.y - room.top) / (room.bottom - room.top), 0., 1.);
        if (vertical) {
            p.x += (side == "left" ? -1. : 1.) * thickness * (1. + .32 * t * t);
        } else {
            p.y += thickness;
        }
        outer.push_back(p);
    }
    Ring outline = line;
    outline.insert(outline.end(), outer.rbegin(), outer.rend());
    return outline;
}
} // namespace prkos::architecture
