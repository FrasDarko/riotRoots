#pragma once
/// @file
/// @brief Vertical parity decomposition of simple metric polygons in the +Y-down world plane.
#include "prkos/geometry/shapes.hpp"
#include <algorithm>
#include <array>
#include <span>
#include <utility>
#include <vector>
namespace prkos::geometry {
/// A nonvertical edge in world metres.
using Edge = std::pair<WorldPoint, WorldPoint>;
/// @brief Evaluate a nonvertical edge at the given world X.
inline double interpolate(Edge edge, double x) {
    auto [a, b] = edge;
    return a.y + (x - a.x) * (b.y - a.y) / (b.x - a.x);
}
/// @brief Decompose the occupied parity intervals of disjoint, simple boundary rings.
/// @param boundaries Non-owning pointers to one exterior and its strictly interior disjoint holes.
/// @param emit Synchronously consumes each temporary trapezoid in positive world winding.
template <class Visitor> void ringSlabs(std::span<const Ring* const> boundaries, Visitor emit) {
    // Vertical order can change only at a vertex station for nonintersecting contours.
    std::vector<double> xs;
    for (auto ring : boundaries) {
        for (auto p : *ring) {
            xs.push_back(p.x);
        }
    }
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    for (size_t j = 1; j < xs.size(); ++j) {
        double l = xs[j - 1], r = xs[j], mid = (l + r) / 2;
        std::vector<Edge> crossings;
        for (auto ring : boundaries) {
            if (ring->empty()) {
                continue;
            }
            auto a = ring->back();
            for (auto b : *ring) {
                if (std::min(a.x, b.x) < mid && mid < std::max(a.x, b.x)) {
                    crossings.emplace_back(a, b);
                }
                a = b;
            }
        }
        std::sort(crossings.begin(), crossings.end(),
                  [&](auto a, auto b) { return interpolate(a, mid) < interpolate(b, mid); });
        for (size_t k = 1; k < crossings.size(); k += 2) {
            auto upper = crossings[k - 1], lower = crossings[k];
            emit(Ring{{l, interpolate(upper, l)},
                      {r, interpolate(upper, r)},
                      {r, interpolate(lower, r)},
                      {l, interpolate(lower, l)}});
        }
    }
}
/// @brief The same decomposition in few pieces: a trapezoid runs on over a station where neither its upper
/// nor its lower edge ends, so their number grows with the points and not with its square.
/// @details For shapes with many holes side by side, such as a wall full of windows. Neighbours meet along
/// vertical lines, where the sides of one may be cut at points the other does not have. Costs the points
/// times the edges that cross one vertical line.
/// @param emit Synchronously consumes each temporary trapezoid in positive world winding.
template <class Visitor> void ringTrapezoids(std::span<const Ring* const> boundaries, Visitor emit) {
    std::vector<Edge> edges; // by their left ends, left to right
    std::vector<double> xs;
    for (const auto* ring : boundaries) {
        for (size_t k = 0; k < ring->size(); ++k) {
            const auto a = (*ring)[k], b = (*ring)[(k + 1) % ring->size()];
            xs.push_back(a.x);
            if (a.x != b.x) {
                edges.push_back(a.x < b.x ? Edge{a, b} : Edge{b, a});
            }
        }
    }
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    std::stable_sort(edges.begin(), edges.end(),
                     [](const Edge& a, const Edge& b) { return a.first.x < b.first.x; });
    struct Piece {
        size_t upper, lower;
        double from;
    };
    std::vector<Piece> open, now;
    std::vector<size_t> crossing;
    size_t next = 0;
    const auto close = [&](const Piece& piece, double to) {
        const auto upper = edges[piece.upper], lower = edges[piece.lower];
        emit(Ring{{piece.from, interpolate(upper, piece.from)},
                  {to, interpolate(upper, to)},
                  {to, interpolate(lower, to)},
                  {piece.from, interpolate(lower, piece.from)}});
    };
    for (size_t j = 1; j < xs.size(); ++j) {
        const double left = xs[j - 1], middle = (left + xs[j]) / 2;
        std::erase_if(crossing, [&](size_t e) { return edges[e].second.x <= left; });
        while (next < edges.size() && edges[next].first.x <= left) {
            crossing.push_back(next++);
        }
        std::sort(crossing.begin(), crossing.end(), [&](size_t a, size_t b) {
            const double ya = interpolate(edges[a], middle), yb = interpolate(edges[b], middle);
            return ya != yb ? ya < yb : a < b;
        });
        now.clear();
        for (size_t k = 1; k < crossing.size(); k += 2) {
            now.push_back({crossing[k - 1], crossing[k], left});
        }
        for (const auto& piece : open) {
            const auto same = std::find_if(now.begin(), now.end(), [&](const Piece& p) {
                return p.upper == piece.upper && p.lower == piece.lower;
            });
            if (same != now.end()) {
                same->from = piece.from;
            } else {
                close(piece, left);
            }
        }
        std::swap(open, now);
    }
    for (const auto& piece : open) {
        close(piece, xs.back());
    }
}
/// @brief Decompose a simple polygon with one optional aperture. Both input rings remain caller-owned.
template <class Visitor> void slabs(const Ring& outline, const Ring& hole, Visitor emit) {
    const std::array<const Ring*, 2> boundaries{&outline, &hole};
    ringSlabs(boundaries, emit);
}
} // namespace prkos::geometry
