// A region of the level's plane given by rings, made quick to ask (private): whether a point lies in it, how
// far its edge is, which stretches of a row it covers.
#pragma once
#include "prkos/geometry/shapes.hpp"

#include <cmath>
#include <cstdint>
#include <vector>

namespace prkos::terrainContact {
inline WorldPoint operator+(WorldPoint a, WorldPoint b) {
    return {a.x + b.x, a.y + b.y};
}
inline WorldPoint operator-(WorldPoint a, WorldPoint b) {
    return {a.x - b.x, a.y - b.y};
}
inline WorldPoint operator*(WorldPoint a, double s) {
    return {a.x * s, a.y * s};
}
inline double dot(WorldPoint a, WorldPoint b) {
    return a.x * b.x + a.y * b.y;
}
inline double length(WorldPoint a) {
    return std::sqrt(dot(a, a));
}
/// The outward normal of an edge of a region with its solid on the right.
inline WorldPoint outwardOf(WorldPoint a, WorldPoint b) {
    const double l = length(b - a);
    return l > 0 ? WorldPoint{(b.y - a.y) / l, -(b.x - a.x) / l} : WorldPoint{0, -1};
}
inline bool overlap(const Bounds& a, const Bounds& b) {
    return a.left <= b.right && b.left <= a.right && a.top <= b.bottom && b.top <= a.bottom;
}
inline bool inside(const Bounds& b, WorldPoint p) {
    return p.x >= b.left && p.x <= b.right && p.y >= b.top && p.y <= b.bottom;
}
inline Bounds grown(const Bounds& b, double by) {
    return {b.left - by, b.right + by, b.top - by, b.bottom + by};
}
double distanceToSegment(WorldPoint p, WorldPoint a, WorldPoint b);

enum class Fill { EvenOdd, NonZero };
/// The edges of some rings sorted into rows half a metre high.
class Region {
public:
    Region() = default;
    Region(const std::vector<Ring>& rings, Fill fill);
    bool empty() const {
        return edges.empty();
    }
    const Bounds& bounds() const {
        return box;
    }
    bool contains(WorldPoint p) const;
    /// The distance to the nearest edge, `limit` where none is nearer.
    double edgeDistance(WorldPoint p, double limit) const;
    /// Set `cells[i]` for every i whose centre x0 + i * step lies inside at the height y.
    void row(double y, double x0, double step, int count, std::uint8_t* cells) const;
    struct Edge {
        WorldPoint a, b;
    };
    /// Every edge, ring by ring.
    const std::vector<Edge>& all() const {
        return edges;
    }

private:
    static constexpr double rowM = .5;
    int rowOf(double y) const {
        return int(std::floor((y - box.top) / rowM));
    }
    Fill rule{};
    Bounds box{};
    std::vector<Edge> edges;
    std::vector<std::vector<std::uint32_t>> rows; ///< Per row, the edges that reach into it.
};
} // namespace prkos::terrainContact
