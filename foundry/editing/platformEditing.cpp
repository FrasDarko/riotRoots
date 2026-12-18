#include "editing/platformEditing.hpp"
#include "editing/tunnelEditing.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace foundry {
namespace {
using prkos::WorldPoint;
using prkos::buildings::Platform;
using prkos::buildings::Tunnel;

WorldPoint minus(WorldPoint a, WorldPoint b) {
    return {a.x - b.x, a.y - b.y};
}
double dot(WorldPoint a, WorldPoint b) {
    return a.x * b.x + a.y * b.y;
}
double length(WorldPoint v) {
    return std::hypot(v.x, v.y);
}
// The parameter of the point of segment a-b nearest `p`, from 0 at `a` to 1 at `b`.
double along(WorldPoint p, WorldPoint a, WorldPoint b) {
    const auto d = minus(b, a);
    const double squared = dot(d, d);
    return squared > 0 ? std::clamp(dot(minus(p, a), d) / squared, 0., 1.) : 0.;
}
WorldPoint lerp(WorldPoint a, WorldPoint b, double t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}
double rounded(double value, double step) {
    return step > 0 ? step * std::round(value / step) : value;
}
// The floor at a tunnel's end point `k`: where a platform meets its mouth.
WorldPoint floorAt(const Tunnel& tunnel, size_t k) {
    const auto at = tunnel.points[k].at;
    if (tunnel.points.size() < 2 || alongFloor(tunnel, k)) {
        return at;
    }
    const auto s = k + 1 < tunnel.points.size() ? k : k - 1;
    const auto a = tunnel.points[s].at, b = tunnel.points[s + 1].at;
    if (prkos::buildings::isShaft(a, b)) {
        return at; // a shaft's mouth has no floor of its own
    }
    const auto up = freeSide(a, b);
    const double half = tunnel.widthAt(k) / 2;
    return {at.x - up.x * half, at.y - up.y * half};
}
// The unit vector square to the segment, pointing down: where the slab lies under its top.
WorldPoint downward(WorldPoint a, WorldPoint b) {
    const auto up = freeSide(a, b);
    return {-up.x, -up.y};
}
} // namespace

const char* targetName(PlatformTarget target) {
    switch (target) {
    case PlatformTarget::Free:
        return "";
    case PlatformTarget::Grid:
        return "grid";
    case PlatformTarget::Step:
        return "15 deg step";
    case PlatformTarget::Ground:
        return "ground";
    case PlatformTarget::RoomFloor:
        return "room floor";
    case PlatformTarget::Platform:
        return "platform";
    case PlatformTarget::TunnelFloor:
        return "tunnel floor";
    case PlatformTarget::PlatformEnd:
        return "platform end";
    }
    return "";
}

PlatformSnap snapPlatformPoint(WorldPoint point, double reach, double gridM,
                               std::span<const Platform> platforms, std::span<const Tunnel> tunnels,
                               std::span<const prkos::buildings::Room> rooms,
                               std::span<const prkos::Path> ground, const prkos::organic::Id& skip) {
    PlatformSnap found{point, PlatformTarget::Free, {}};
    double best = reach;
    auto take = [&](WorldPoint at, double distance, PlatformTarget target, const prkos::organic::Id& owner) {
        if (distance <= best) {
            best = distance;
            found = {at, target, owner};
        }
    };
    // The strongest targets first: a weaker one is looked for only where none of these is in reach.
    for (const auto& platform : platforms) {
        if (platform.id != skip && !platform.points.empty()) {
            for (const auto& end : {platform.points.front(), platform.points.back()}) {
                take(end, length(minus(point, end)), PlatformTarget::PlatformEnd, platform.id);
            }
        }
    }
    if (found.target != PlatformTarget::Free) {
        return found;
    }
    for (const auto& tunnel : tunnels) {
        if (tunnel.points.empty()) {
            continue;
        }
        for (const auto k : {size_t{0}, tunnel.points.size() - 1}) {
            const auto floor = floorAt(tunnel, k);
            take(floor, length(minus(point, floor)), PlatformTarget::TunnelFloor, tunnel.id);
        }
    }
    if (found.target != PlatformTarget::Free) {
        return found;
    }
    auto lines = [&](const auto& points, PlatformTarget target, const prkos::organic::Id& owner) {
        for (size_t s = 0; s + 1 < points.size(); ++s) {
            const WorldPoint a = points[s], b = points[s + 1];
            const double distance = length(minus(point, lerp(a, b, along(point, a, b))));
            take(pointOnSegment(point, a, b, gridM, reach), distance, target, owner);
        }
    };
    for (const auto& platform : platforms) {
        if (platform.id != skip) {
            lines(platform.points, PlatformTarget::Platform, platform.id);
        }
    }
    if (found.target != PlatformTarget::Free) {
        return found;
    }
    for (const auto& room : rooms) {
        const auto& b = room.bounds;
        if (point.x >= b.left - reach && point.x <= b.right + reach) {
            take({std::clamp(rounded(point.x, gridM), b.left, b.right), b.bottom},
                 std::abs(point.y - b.bottom), PlatformTarget::RoomFloor, room.id);
        }
    }
    if (found.target != PlatformTarget::Free) {
        return found;
    }
    for (const auto& path : ground) {
        lines(path.points, PlatformTarget::Ground, path.id);
    }
    if (found.target == PlatformTarget::Free && gridM > 0) {
        found = {{rounded(point.x, gridM), rounded(point.y, gridM)}, PlatformTarget::Grid, {}};
    }
    return found;
}

WorldPoint keepPlatformPoint(const Platform& platform, size_t k, WorldPoint point) {
    const auto& points = platform.points;
    const double steepest = std::tan(prkos::buildings::platformSlopeDeg * std::numbers::pi / 180);
    const double gap = prkos::minimumPointSpacingM;
    // The way the platform runs across, from a segment that does not end at the point being placed.
    double sense = 0;
    for (size_t s = 0; s + 1 < points.size() && sense == 0; ++s) {
        if (s != k && s + 1 != k) {
            sense = points[s + 1].x > points[s].x ? 1 : -1;
        }
    }
    std::optional<WorldPoint> before, after;
    if (k > 0 && k - 1 < points.size()) {
        before = points[k - 1];
    }
    if (k + 1 < points.size()) {
        after = points[k + 1];
    }
    if (sense == 0 && before && after) {
        sense = after->x > before->x ? 1 : -1; // the middle of three
    }
    if (sense == 0) {
        // A first segment runs the way it is drawn; one straight up leans right.
        const auto* other = before ? &*before : after ? &*after : nullptr;
        if (!other) {
            return point;
        }
        const double dx = before ? point.x - other->x : other->x - point.x;
        sense = dx < 0 ? -1 : 1;
    }
    // Across: past the point before it and short of the one after, in the sense the platform runs.
    double low = -std::numeric_limits<double>::infinity(), high = std::numeric_limits<double>::infinity();
    auto across = [&](const std::optional<WorldPoint>& p, bool ahead) {
        if (!p) {
            return;
        }
        const double edge = p->x + (ahead == (sense > 0) ? -gap : gap);
        (ahead == (sense > 0) ? high : low) = edge;
    };
    across(before, false);
    across(after, true);
    WorldPoint kept{std::clamp(point.x, low, std::max(low, high)), point.y};
    // Up or down: within the slope of both neighbours, which a valid platform always leaves room for.
    double top = -std::numeric_limits<double>::infinity(), bottom = std::numeric_limits<double>::infinity();
    for (const auto& p : {before, after}) {
        if (p) {
            const double rise = steepest * std::abs(kept.x - p->x);
            top = std::max(top, p->y - rise);
            bottom = std::min(bottom, p->y + rise);
        }
    }
    kept.y = std::clamp(kept.y, top, std::max(top, bottom));
    return kept;
}

std::optional<PlatformPart> platformPartAt(const Platform& platform, WorldPoint point, double reach) {
    const auto& points = platform.points;
    std::optional<PlatformPart> found;
    double best = reach;
    for (size_t k = 0; k < points.size(); ++k) {
        const double d = length(minus(point, points[k]));
        if (d <= best) {
            best = d;
            found = PlatformPart{PlatformPart::Point, k, points[k]};
        }
    }
    if (found || points.size() < 2) {
        return found;
    }
    for (size_t s = 0; s + 1 < points.size(); ++s) {
        const auto a = points[s], b = points[s + 1];
        const auto at = lerp(a, b, along(point, a, b));
        const double d = length(minus(point, at));
        if (d <= best) {
            best = d;
            found = PlatformPart{PlatformPart::Segment, s, at};
        }
    }
    if (found) {
        return found;
    }
    // Inside the slab under a segment.
    for (size_t s = 0; s + 1 < points.size(); ++s) {
        const auto a = points[s], b = points[s + 1];
        const auto at = lerp(a, b, along(point, a, b));
        const double under = dot(minus(point, at), downward(a, b));
        if (under >= 0 && under <= platform.thicknessM) {
            return PlatformPart{PlatformPart::Segment, s, at};
        }
    }
    return std::nullopt;
}

Platform withPlatformPoint(const Platform& platform, size_t segment, WorldPoint at) {
    auto next = platform;
    next.points.insert(next.points.begin() + std::ptrdiff_t(segment + 1), at);
    return next;
}
} // namespace foundry
