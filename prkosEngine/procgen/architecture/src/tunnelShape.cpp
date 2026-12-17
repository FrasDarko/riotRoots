#include "prkos/procgen/architecture/tunnelShape.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace prkos::architecture {
namespace {
using organic::Ring;
constexpr std::array<std::string_view, 3> floors{"curved", "straight", "segmented"};
constexpr std::array<std::string_view, 4> ceilings{"follow", "level", "arched", "segmented"};
constexpr double stepM = .25; // the most the stations along a tunnel lie apart

// Ease each change of slope of a line (increasing X) over up to `knee` metres on either side of its
// corner: a parabola, or a chamfer of two straight runs.
Ring eased(const Ring& line, double knee, bool chamfer) {
    Ring out{line.front()};
    for (size_t i = 1; i + 1 < line.size(); ++i) {
        const auto a = line[i - 1], k = line[i], b = line[i + 1];
        const double reach = std::min({knee, (k.x - a.x) * .5, (b.x - k.x) * .5});
        const double before = (k.y - a.y) / (k.x - a.x), after = (b.y - k.y) / (b.x - k.x);
        if (std::abs(before - after) < 1e-9 || reach <= 0.) {
            out.push_back(k);
            continue;
        }
        // A quadratic Bezier through the two tangent points with the corner as its control point.
        const WorldPoint p{k.x - reach, k.y - before * reach}, q{k.x + reach, k.y + after * reach};
        const int pieces = chamfer ? 2 : 8;
        for (int j = 0; j <= pieces; ++j) {
            const double t = double(j) / pieces, u = 1. - t;
            out.push_back(
                {u * u * p.x + 2. * u * t * k.x + t * t * q.x, u * u * p.y + 2. * u * t * k.y + t * t * q.y});
        }
    }
    out.push_back(line.back());
    return out;
}
// The same line with points at most stepM apart along X.
Ring stations(const Ring& line) {
    Ring out{line.front()};
    for (size_t i = 1; i < line.size(); ++i) {
        const auto a = line[i - 1], b = line[i];
        const int pieces = std::max(1, int(std::ceil((b.x - a.x) / stepM)));
        for (int j = 1; j <= pieces; ++j) {
            const double t = double(j) / pieces;
            out.push_back({std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)});
        }
    }
    return out;
}
double smoothstep(double t) {
    t = std::clamp(t, 0., 1.);
    return t * t * (3. - 2. * t);
}
} // namespace

std::span<const std::string_view> tunnelFloorProfiles() {
    return floors;
}
std::span<const std::string_view> tunnelCeilingProfiles() {
    return ceilings;
}

TunnelLines tunnelLines(const Ring& path, const TunnelDesign& design, double slabM) {
    if (path.size() < 2) {
        return {}; // no span, no tunnel
    }
    TunnelLines lines;
    const auto& profile = design.floorProfile;
    const double knee = profile == "straight" ? .3 : profile == "segmented" ? 1.2 : .9;
    lines.floor = stations(eased(path, knee, profile == "segmented"));
    const auto& floor = lines.floor;
    const double x0 = floor.front().x, x1 = floor.back().x, length = std::max(x1 - x0, 1e-6);
    const double clearance = std::max(design.clearanceM, 0.), rise = std::max(design.ceilingRiseM, 0.);
    const double highest = std::ranges::min(floor, {}, &WorldPoint::y).y;
    // The straight segments of a segmented ceiling join over stations about three metres apart, each
    // lifted as far as it must to clear the floor under it.
    const auto& shape = design.ceilingProfile;
    const int segments = std::max(1, int(std::lround(length / 3.)));
    std::vector<double> chords(floor.size());
    if (shape == "segmented") {
        size_t first = 0;
        for (int s = 1; s <= segments; ++s) {
            const double end = x0 + length * s / segments;
            size_t last = first;
            while (last + 1 < floor.size() && floor[last + 1].x <= end + 1e-9) {
                ++last;
            }
            const auto a = floor[first], b = floor[last];
            double lift = 0.;
            for (size_t i = first; i <= last; ++i) {
                const double t = b.x > a.x ? (floor[i].x - a.x) / (b.x - a.x) : 0.;
                lift = std::max(lift, std::lerp(a.y, b.y, t) - floor[i].y);
            }
            for (size_t i = first; i <= last; ++i) {
                const double t = b.x > a.x ? (floor[i].x - a.x) / (b.x - a.x) : 0.;
                chords[i] = std::lerp(a.y, b.y, t) - lift - clearance;
            }
            first = last;
        }
    }
    const int arches = std::max(1, int(std::lround(length / 9.)));
    const double transition = std::max(design.transitionM, 1e-3);
    for (size_t i = 0; i < floor.size(); ++i) {
        const auto p = floor[i];
        const double clear = p.y - clearance;
        double y = clear;
        if (shape == "level") {
            y = highest - clearance - rise;
        } else if (shape == "arched") {
            const double t = (p.x - x0) / length * arches;
            y = clear - rise * std::sin(std::numbers::pi * (t - std::floor(std::min(t, arches - 1e-9))));
        } else if (shape == "segmented") {
            y = chords[i];
        }
        // The flares ease in from each mouth.
        y -= design.entranceFlareM * (1. - smoothstep((p.x - x0) / transition));
        y -= design.exitFlareM * (1. - smoothstep((x1 - p.x) / transition));
        y = std::min(y, clear);
        lines.ceiling.push_back({p.x, y});
        lines.roof.push_back({p.x, y - slabM});
    }
    return lines;
}
} // namespace prkos::architecture
