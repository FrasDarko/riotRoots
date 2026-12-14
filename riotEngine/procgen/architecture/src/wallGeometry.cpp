#include "enclosure.hpp"
#include "riot/procgen/architecture/roomBoundary.hpp"
#include <algorithm>
#include <cmath>

namespace riot::architecture {
double roomThickness(double specified, double span, bool vertical, bool partition) {
    if (specified > 0.) {
        return specified;
    }
    if (vertical) {
        return partition ? .18 : std::clamp(.16 + .035 * span, .22, .65);
    }
    return std::clamp(.16 + .014 * span, .19, .54);
}
BoundaryEdit automaticBoundary(const Region& room, std::string_view side) {
    BoundaryEdit edit;
    if (room.purpose == "wing") {
        if (side == "left") {
            edit.riseM = .12 * (room.bounds.right - room.bounds.left);
        } else if (side == "roof") {
            edit.bowM = .15 * (room.bounds.bottom - room.bounds.top);
        }
    }
    return edit;
}
Ring roomProfile(const Region& room, std::string_view side) {
    const auto b = room.bounds;
    const bool vertical = side == "left" || side == "right";
    const bool left = side == "left";
    const auto& edits = room.envelope->boundaries;
    auto it = edits.find(std::string(side));
    const auto automatic = it == edits.end() ? automaticBoundary(room, side) : BoundaryEdit{};
    const auto& edit = it == edits.end() ? automatic : it->second;
    if (!edit.lockedProfile.empty()) {
        auto result = edit.lockedProfile;
        for (auto& p : result) {
            p.x += b.left - edit.lockOrigin.value_or(WorldPoint{}).x;
            p.y += b.top - edit.lockOrigin.value_or(WorldPoint{}).y;
        }
        return result;
    }
    const double width = b.right - b.left, height = b.bottom - b.top;
    const double lean = edit.riseM, bow = edit.bowM;
    const double limit = .32 * (vertical ? width : height);
    // Profile stations belong to the boundary, independent of zoom. A quadratic rise and
    // fall gives the roof a single quiet crown. Straight runs need just two endpoints.
    const int steps = std::abs(bow) > .001 ? 16 : 1;
    Ring line;
    for (int i = 0; i <= steps; ++i) {
        const double t = double(i) / steps;
        const double offset =
            std::clamp(lean * (vertical ? 1. - t : t) + 4. * bow * t * (1. - t), -limit, limit);
        if (vertical) {
            line.push_back({left ? b.left + offset : b.right - offset, std::lerp(b.top, b.bottom, t)});
        } else {
            line.push_back({std::lerp(b.left, b.right, t), (side == "floor" ? b.bottom : b.top) - offset});
        }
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
Ring roundCorners(const Ring& ring, std::initializer_list<size_t> corners, double radius) {
    constexpr int steps = 6;
    Ring rounded;
    for (size_t i = 0; i < ring.size(); ++i) {
        const auto at = ring[i];
        if (std::ranges::find(corners, i) == corners.end()) {
            rounded.push_back(at);
            continue;
        }
        auto toward = [&](WorldPoint other) {
            const double length = std::hypot(other.x - at.x, other.y - at.y),
                         t = length > 0. ? std::min(radius, .45 * length) / length : 0.;
            return WorldPoint{std::lerp(at.x, other.x, t), std::lerp(at.y, other.y, t)};
        };
        const auto from = toward(ring[(i + ring.size() - 1) % ring.size()]),
                   to = toward(ring[(i + 1) % ring.size()]);
        // A quadratic curve with the corner as its control point is tangent to both edges.
        for (int k = 0; k <= steps; ++k) {
            const double t = double(k) / steps, u = 1. - t;
            rounded.push_back({u * u * from.x + 2. * u * t * at.x + t * t * to.x,
                               u * u * from.y + 2. * u * t * at.y + t * t * to.y});
        }
    }
    return rounded;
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
} // namespace riot::architecture
