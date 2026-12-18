/// @file
/// @brief Internal to the buildings module: plane vector helpers and the control polygon of a cast ring,
/// shared by the rooms' casting (buildings.cpp), the tunnels' (tunnels.cpp), the platforms'
/// (platforms.cpp) and the supports' placement (supportPlacement.cpp); and how round profile E is, shared
/// with the extrusion (extrusion.cpp).
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <vector>

namespace prkos::buildings::detail {
/// A corner's arc has a control point at least every this many radians: the curve through them is round.
inline constexpr double arcStep = std::numbers::pi / 24;
/// Curved stretches of a cast ring are drawn in chords this long.
inline constexpr double chordM = .1;
/// A corner's curve takes at most this share of either edge it leaves.
inline constexpr double edgeShare = .45;
/// Profile E: how round an edge of the cast section is in depth, as a share of the structure's local
/// thickness there; no more than `roundLimit` of the thickness or of the depth, nor than `roundestM`.
inline constexpr double roundShare = .436, roundLimit = .49, roundestM = .35;

inline double cross(WorldPoint a, WorldPoint b) {
    return a.x * b.y - a.y * b.x;
}
inline double dot(WorldPoint a, WorldPoint b) {
    return a.x * b.x + a.y * b.y;
}
inline WorldPoint minus(WorldPoint a, WorldPoint b) {
    return {a.x - b.x, a.y - b.y};
}
inline WorldPoint plus(WorldPoint a, WorldPoint b) {
    return {a.x + b.x, a.y + b.y};
}
inline WorldPoint times(WorldPoint v, double s) {
    return {v.x * s, v.y * s};
}
inline double length(WorldPoint v) {
    return std::hypot(v.x, v.y);
}
/// The direction of `v`; to the right for no length.
inline WorldPoint unit(WorldPoint v) {
    const double l = length(v);
    return l > 0 ? WorldPoint{v.x / l, v.y / l} : WorldPoint{1, 0};
}
/// Square to a direction to the right: downwards.
inline WorldPoint downward(WorldPoint along) {
    return {-along.y, along.x};
}
/// The outward normal of an edge whose solid lies on its right.
inline WorldPoint outward(WorldPoint a, WorldPoint b) {
    const double length = std::hypot(b.x - a.x, b.y - a.y);
    return {(b.y - a.y) / length, -(b.x - a.x) / length};
}
/// The turn of a ring at `at`, radians: positive to the right (on screen), towards its solid.
inline double turnAt(WorldPoint before, WorldPoint at, WorldPoint after) {
    const auto u = minus(at, before), v = minus(after, at);
    return std::atan2(cross(u, v), dot(u, v));
}

/// The control polygon of a cast ring. Each corner is a circular arc tangent to both its edges, leaving
/// them its reach from the corner, with a control point at least every `arcStep`; along each edge
/// between the arcs lie points at most `step(edge)` apart, the two nearest an arc spaced as the arc's.
/// Every point lies `offset(edge, u)` out from its edge, `u` metres from the edge's start; an arc moves
/// with the edge it leaves at one end and the edge it meets at the other. A corner with no reach stays
/// sharp: its point three times. `edgeOf`, when given, receives for each control point the edge it
/// belongs to; the first half of a corner's arc belongs to the edge coming in.
template <class Offset, class Step>
Ring ringControls(const Ring& ring, std::span<const double> reaches, const Offset& offset, const Step& step,
                  std::vector<size_t>* edgeOf = nullptr) {
    struct Edge {
        WorldPoint a, along, normal;
        double length;
    };
    const size_t n = ring.size();
    std::vector<Edge> edges;
    for (size_t i = 0; i < n; ++i) {
        const auto a = ring[i], b = ring[(i + 1) % n];
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        edges.push_back({a, {(b.x - a.x) / length, (b.y - a.y) / length}, outward(a, b), length});
    }
    const auto place = [&](size_t e, double u) {
        const auto& edge = edges[e];
        const double d = offset(e, u);
        return WorldPoint{edge.a.x + edge.along.x * u + edge.normal.x * d,
                          edge.a.y + edge.along.y * u + edge.normal.y * d};
    };
    // Each corner's arc, from the edge coming in to the edge going out, and how far apart its points lie.
    std::vector<Ring> arcs(n);
    std::vector<double> spacing(n, 0.);
    for (size_t i = 0; i < n; ++i) {
        const size_t in = (i + n - 1) % n;
        const auto& from = edges[in];
        const auto& to = edges[i];
        const double turn = std::atan2(cross(from.along, to.along), dot(from.along, to.along));
        if (reaches[i] <= 0 || std::abs(turn) < 1e-9) {
            arcs[i] = {ring[i], ring[i], ring[i]};
            continue;
        }
        const double radius = reaches[i] / std::tan(std::abs(turn) / 2);
        const int pieces = std::max(2, int(std::ceil(std::abs(turn) / arcStep)));
        spacing[i] = radius * std::abs(turn) / pieces;
        // The centre lies a radius from where the arc meets the edge, on the side the ring turns to.
        const WorldPoint side =
            turn > 0 ? WorldPoint{-from.along.y, from.along.x} : WorldPoint{from.along.y, -from.along.x};
        const WorldPoint meet{ring[i].x - from.along.x * reaches[i], ring[i].y - from.along.y * reaches[i]};
        const WorldPoint leave{ring[i].x + to.along.x * reaches[i], ring[i].y + to.along.y * reaches[i]};
        const WorldPoint centre{meet.x + side.x * radius, meet.y + side.y * radius};
        const auto start = place(in, from.length - reaches[i]), end = place(i, reaches[i]);
        const WorldPoint radial{meet.x - centre.x, meet.y - centre.y};
        arcs[i].push_back(start);
        for (int k = 1; k < pieces; ++k) {
            const double t = double(k) / pieces, c = std::cos(turn * t), sn = std::sin(turn * t);
            arcs[i].push_back({centre.x + radial.x * c - radial.y * sn + (1 - t) * (start.x - meet.x) +
                                   t * (end.x - leave.x),
                               centre.y + radial.x * sn + radial.y * c + (1 - t) * (start.y - meet.y) +
                                   t * (end.y - leave.y)});
        }
        arcs[i].push_back(end); // exactly on its edge, so a straight edge stays exactly straight
    }
    Ring controls;
    std::vector<size_t> edgeIndex;
    for (size_t i = 0; i < n; ++i) {
        controls.insert(controls.end(), arcs[i].begin(), arcs[i].end());
        for (size_t k = 0; k < arcs[i].size(); ++k) {
            edgeIndex.push_back(2 * k < arcs[i].size() - 1 ? (i + n - 1) % n : i);
        }
        // Then the edge on to the next arc.
        const size_t next = (i + 1) % n;
        const double from = std::max(reaches[i], 0.), to = edges[i].length - std::max(reaches[next], 0.);
        const double inner = from + 2 * spacing[i], outer = to - 2 * spacing[next];
        std::vector<double> along{from + spacing[i], inner, outer, to - spacing[next]};
        if (outer > inner) {
            const int pieces = int(std::ceil((outer - inner) / step(i)));
            for (int j = 1; j < pieces; ++j) {
                along.push_back(inner + (outer - inner) * j / pieces);
            }
        }
        std::sort(along.begin(), along.end());
        double last = from;
        for (const double u : along) {
            if (u > last + 1e-3 && u < to - 1e-3) {
                controls.push_back(place(i, u));
                edgeIndex.push_back(i);
                last = u;
            }
        }
    }
    if (edgeOf) {
        *edgeOf = std::move(edgeIndex);
    }
    return controls;
}
} // namespace prkos::buildings::detail
