#include "editing/tunnelEditing.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace foundry {
namespace {
using prkos::WorldPoint;
using prkos::buildings::OpeningKind;
using prkos::buildings::Tunnel;
using prkos::buildings::Wall;

constexpr double shortestWidthM = .5, widestM = 12; // as Tunnel::valid allows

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
// The segment that sets how the tunnel lies across its line at point `k`: the one from it, or to the last.
size_t segmentAt(const Tunnel& tunnel, size_t k) {
    return k + 1 < tunnel.points.size() ? k : k - 1;
}
WorldPoint normalAt(const Tunnel& tunnel, size_t k) {
    const auto s = segmentAt(tunnel, k);
    return freeSide(tunnel.points[s].at, tunnel.points[s + 1].at);
}
// The foot of an opening: where a tunnel drawn along its floor meets it.
WorldPoint footOf(const prkos::buildings::Cut& cut) {
    const auto& b = cut.box;
    const double middle = (b.left + b.right) / 2;
    if (cut.opening.kind == OpeningKind::Hatch) {
        return {middle, (b.top + b.bottom) / 2};
    }
    if (cut.opening.kind == OpeningKind::Entrance && cut.opening.wall == Wall::Roof) {
        return {middle, b.top};
    }
    return {middle, b.bottom}; // a side wall's foot, or the underside of a floor slab
}
double boxDistance(WorldPoint p, const prkos::Bounds& b) {
    return std::hypot(std::max({b.left - p.x, p.x - b.right, 0.}),
                      std::max({b.top - p.y, p.y - b.bottom, 0.}));
}
} // namespace

const char* targetName(TunnelTarget target) {
    switch (target) {
    case TunnelTarget::Free:
        return "";
    case TunnelTarget::Grid:
        return "grid";
    case TunnelTarget::Step:
        return "15 deg step";
    case TunnelTarget::RoomFloor:
        return "room floor";
    case TunnelTarget::Tunnel:
        return "tunnel: branch";
    case TunnelTarget::Opening:
        return "opening";
    case TunnelTarget::TunnelEnd:
        return "tunnel end";
    }
    return "";
}

TunnelSnap snapTunnelPoint(WorldPoint point, double reach, double gridM, std::span<const Tunnel> tunnels,
                           std::span<const prkos::buildings::Room> rooms,
                           std::span<const prkos::buildings::Building> cast, const prkos::organic::Id& skip) {
    TunnelSnap found{point, TunnelTarget::Free, {}};
    double best = reach;
    auto take = [&](WorldPoint at, double distance, TunnelTarget target, const prkos::organic::Id& owner) {
        if (distance <= best) {
            best = distance;
            found = {at, target, owner};
        }
    };
    for (const auto& tunnel : tunnels) {
        if (tunnel.id != skip && !tunnel.points.empty()) {
            for (const auto& end : {tunnel.points.front(), tunnel.points.back()}) {
                take(end.at, length(minus(point, end.at)), TunnelTarget::TunnelEnd, tunnel.id);
            }
        }
    }
    if (found.target != TunnelTarget::Free) {
        return found;
    }
    for (const auto& building : cast) {
        for (const auto& cut : building.openings) {
            if (!cut.opening.closed && (skip.empty() || cut.opening.other != skip)) {
                take(footOf(cut), boxDistance(point, cut.box), TunnelTarget::Opening, cut.opening.room);
            }
        }
    }
    if (found.target != TunnelTarget::Free) {
        return found;
    }
    for (const auto& tunnel : tunnels) {
        if (tunnel.id == skip) {
            continue;
        }
        for (size_t s = 0; s + 1 < tunnel.points.size(); ++s) {
            const auto a = tunnel.points[s].at, b = tunnel.points[s + 1].at;
            const double distance = length(minus(point, lerp(a, b, along(point, a, b))));
            take(pointOnSegment(point, a, b, gridM, reach), distance, TunnelTarget::Tunnel, tunnel.id);
        }
    }
    if (found.target != TunnelTarget::Free) {
        return found;
    }
    for (const auto& room : rooms) {
        const auto& b = room.bounds;
        if (point.x >= b.left - reach && point.x <= b.right + reach) {
            take({std::clamp(rounded(point.x, gridM), b.left, b.right), b.bottom},
                 std::abs(point.y - b.bottom), TunnelTarget::RoomFloor, room.id);
        }
    }
    if (found.target == TunnelTarget::Free && gridM > 0) {
        found = {{rounded(point.x, gridM), rounded(point.y, gridM)}, TunnelTarget::Grid, {}};
    }
    return found;
}

WorldPoint pointOnSegment(WorldPoint point, WorldPoint a, WorldPoint b, double gridM, double reach) {
    const auto nearest = lerp(a, b, along(point, a, b));
    if (gridM <= 0) {
        return nearest;
    }
    const auto gridded = lerp(a, b, along({rounded(point.x, gridM), rounded(point.y, gridM)}, a, b));
    return length(minus(point, gridded)) <= reach ? gridded : nearest;
}

WorldPoint constrainDirection(WorldPoint from, WorldPoint point, double gridM) {
    const auto d = minus(point, from);
    const double distance = length(d);
    if (distance <= 0) {
        return point;
    }
    constexpr int steps = 24; // of 15 degrees
    const auto k = int(std::lround(std::atan2(d.y, d.x) / (2 * std::numbers::pi / steps)));
    const int turn = ((k % steps) + steps) % steps;
    // Whole quarter turns exactly, so that a level or upright segment stays exactly so.
    const double angle = turn * 2 * std::numbers::pi / steps;
    const WorldPoint unit = turn == 0    ? WorldPoint{1, 0}
                            : turn == 6  ? WorldPoint{0, 1}
                            : turn == 12 ? WorldPoint{-1, 0}
                            : turn == 18 ? WorldPoint{0, -1}
                                         : WorldPoint{std::cos(angle), std::sin(angle)};
    const double reach = gridM > 0 ? std::max(gridM, rounded(distance, gridM)) : distance;
    return {from.x + unit.x * reach, from.y + unit.y * reach};
}

WorldPoint freeSide(WorldPoint a, WorldPoint b) {
    const auto d = minus(b, a);
    const double l = length(d);
    if (l <= 0) {
        return {0, -1};
    }
    // Square to the segment, the way the generator lays a floor's space: on the side that faces up.
    WorldPoint across{-d.y / l, d.x / l};
    if (!(across.y < 0)) {
        across = {-across.x, -across.y};
    }
    return across;
}

bool alongFloor(const Tunnel& tunnel, size_t k) {
    const auto s = segmentAt(tunnel, k);
    return tunnel.line == prkos::buildings::TunnelLine::Floor &&
           !prkos::buildings::isShaft(tunnel.points[s].at, tunnel.points[s + 1].at);
}

WorldPoint widthHandle(const Tunnel& tunnel, size_t k) {
    const auto n = normalAt(tunnel, k);
    const double reach = alongFloor(tunnel, k) ? tunnel.widthAt(k) : tunnel.widthAt(k) / 2;
    const auto at = tunnel.points[k].at;
    return {at.x + n.x * reach, at.y + n.y * reach};
}

double widthFromHandle(const Tunnel& tunnel, size_t k, WorldPoint point, double stepM) {
    const double across = dot(minus(point, tunnel.points[k].at), normalAt(tunnel, k));
    const double width = alongFloor(tunnel, k) ? across : 2 * across;
    return std::clamp(rounded(width, stepM), shortestWidthM, widestM);
}

std::optional<TunnelPart> tunnelPartAt(const Tunnel& tunnel, WorldPoint point, double reach, bool handles) {
    const auto& points = tunnel.points;
    std::optional<TunnelPart> found;
    double best = reach;
    for (size_t k = 0; k < points.size(); ++k) {
        const double d = length(minus(point, points[k].at));
        if (d <= best) {
            best = d;
            found = TunnelPart{TunnelPart::Point, k, points[k].at};
        }
    }
    if (found || points.size() < 2) {
        return found;
    }
    if (handles) {
        for (size_t k = 0; k < points.size(); ++k) {
            const auto handle = widthHandle(tunnel, k);
            const double d = length(minus(point, handle));
            if (d <= best) {
                best = d;
                found = TunnelPart{TunnelPart::Width, k, points[k].at};
            }
        }
        if (found) {
            return found;
        }
    }
    for (size_t s = 0; s + 1 < points.size(); ++s) {
        const auto a = points[s].at, b = points[s + 1].at;
        const auto at = lerp(a, b, along(point, a, b));
        const double d = length(minus(point, at));
        if (d <= best) {
            best = d;
            found = TunnelPart{TunnelPart::Segment, s, at};
        }
    }
    if (found) {
        return found;
    }
    // Inside the clear space along a segment.
    for (size_t s = 0; s + 1 < points.size(); ++s) {
        const auto a = points[s].at, b = points[s + 1].at;
        const double t = along(point, a, b);
        const auto at = lerp(a, b, t);
        const double width = tunnel.widthAt(s) + (tunnel.widthAt(s + 1) - tunnel.widthAt(s)) * t;
        const double across = dot(minus(point, at), freeSide(a, b));
        const bool floor =
            tunnel.line == prkos::buildings::TunnelLine::Floor && !prkos::buildings::isShaft(a, b);
        if (floor ? across >= 0 && across <= width : std::abs(across) <= width / 2) {
            return TunnelPart{TunnelPart::Segment, s, at};
        }
    }
    return std::nullopt;
}

Tunnel withPoint(const Tunnel& tunnel, size_t segment, WorldPoint at) {
    auto next = tunnel;
    const auto &a = tunnel.points[segment], &b = tunnel.points[segment + 1];
    prkos::buildings::TunnelPoint inserted{at};
    if (a.widthM || b.widthM) {
        const double t = along(at, a.at, b.at);
        inserted.widthM =
            tunnel.widthAt(segment) + (tunnel.widthAt(segment + 1) - tunnel.widthAt(segment)) * t;
    }
    next.points.insert(next.points.begin() + std::ptrdiff_t(segment + 1), inserted);
    return next;
}

prkos::organic::Bounds spaceOf(const Tunnel& tunnel) {
    size_t longest = 0;
    double most = -1;
    for (size_t k = 0; k + 1 < tunnel.points.size(); ++k) {
        if (const double l = length(minus(tunnel.points[k + 1].at, tunnel.points[k].at)); l > most) {
            most = l;
            longest = k;
        }
    }
    const auto a = tunnel.points[longest].at, b = tunnel.points[longest + 1].at;
    const auto up = freeSide(a, b);
    prkos::organic::Bounds box{a.x, a.x, a.y, a.y};
    for (const size_t k : {longest, longest + 1}) {
        const auto p = tunnel.points[k].at;
        const double width = tunnel.widthAt(k);
        const double above = alongFloor(tunnel, longest) ? width : width / 2, below = above - width;
        for (const double across : {above, below}) {
            const WorldPoint q{p.x + up.x * across, p.y + up.y * across};
            box = {std::min(box.left, q.x), std::max(box.right, q.x), std::min(box.top, q.y),
                   std::max(box.bottom, q.y)};
        }
    }
    return box;
}

void carryWindows(const Tunnel& was, Tunnel& tunnel) {
    if (was.windows.empty() || tunnel.windows != was.windows || tunnel.points.size() != was.points.size()) {
        return;
    }
    const auto by = minus(tunnel.points[0].at, was.points[0].at);
    for (size_t k = 0; k < was.points.size(); ++k) {
        if (length(minus(minus(tunnel.points[k].at, was.points[k].at), by)) > 1e-9) {
            return;
        }
    }
    for (auto& window : tunnel.windows) {
        window.bounds.left += by.x;
        window.bounds.right += by.x;
        window.bounds.top += by.y;
        window.bounds.bottom += by.y;
    }
}

double slopeDeg(WorldPoint a, WorldPoint b) {
    return std::atan2(a.y - b.y, std::abs(b.x - a.x)) * 180 / std::numbers::pi;
}
} // namespace foundry
