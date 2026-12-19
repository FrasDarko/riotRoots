#include "region.hpp"

#include <algorithm>

namespace prkos::terrainContact {
double distanceToSegment(WorldPoint p, WorldPoint a, WorldPoint b) {
    const WorldPoint e = b - a;
    const double square = dot(e, e);
    const double t = square > 0 ? std::clamp(dot(p - a, e) / square, 0., 1.) : 0.;
    return length(p - (a + e * t));
}

Region::Region(const std::vector<Ring>& rings, Fill fill) : rule(fill) {
    bool first = true;
    for (const auto& ring : rings) {
        for (size_t k = 0; ring.size() >= 3 && k < ring.size(); ++k) {
            const WorldPoint a = ring[k], b = ring[(k + 1) % ring.size()];
            box = first ? Bounds{a.x, a.x, a.y, a.y}
                        : Bounds{std::min(box.left, a.x), std::max(box.right, a.x), std::min(box.top, a.y),
                                 std::max(box.bottom, a.y)};
            first = false;
            edges.push_back({a, b});
        }
    }
    if (edges.empty()) {
        return;
    }
    rows.resize(size_t(rowOf(box.bottom) + 1));
    for (size_t e = 0; e < edges.size(); ++e) {
        const auto [low, high] = std::minmax(edges[e].a.y, edges[e].b.y);
        for (int r = rowOf(low); r <= rowOf(high); ++r) {
            rows[size_t(r)].push_back(std::uint32_t(e));
        }
    }
}

bool Region::contains(WorldPoint p) const {
    if (edges.empty() || !inside(box, p)) {
        return false;
    }
    int winding = 0, crossings = 0;
    for (const auto k : rows[size_t(rowOf(p.y))]) {
        const auto& [a, b] = edges[k];
        if ((a.y <= p.y) != (b.y <= p.y) && a.x + (p.y - a.y) / (b.y - a.y) * (b.x - a.x) > p.x) {
            winding += b.y > a.y ? 1 : -1;
            ++crossings;
        }
    }
    return rule == Fill::EvenOdd ? (crossings & 1) != 0 : winding != 0;
}

double Region::edgeDistance(WorldPoint p, double limit) const {
    double best = limit;
    if (edges.empty() || !inside(grown(box, limit), p)) {
        return best;
    }
    const int from = std::max(0, rowOf(p.y - limit)), to = std::min(int(rows.size()) - 1, rowOf(p.y + limit));
    for (int r = from; r <= to; ++r) {
        for (const auto k : rows[size_t(r)]) {
            const auto& [a, b] = edges[k];
            if (std::min(a.x, b.x) - p.x < best && p.x - std::max(a.x, b.x) < best) {
                best = std::min(best, distanceToSegment(p, a, b));
            }
        }
    }
    return best;
}

void Region::row(double y, double x0, double step, int count, std::uint8_t* cells) const {
    if (edges.empty() || y < box.top || y > box.bottom) {
        return;
    }
    std::vector<std::pair<double, int>> crossings;
    for (const auto k : rows[size_t(rowOf(y))]) {
        const auto& [a, b] = edges[k];
        if ((a.y <= y) != (b.y <= y)) {
            crossings.emplace_back(a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x), b.y > a.y ? 1 : -1);
        }
    }
    std::ranges::sort(crossings);
    int winding = 0;
    for (size_t k = 0; k + 1 < crossings.size(); ++k) {
        winding += rule == Fill::EvenOdd ? (k & 1 ? -1 : 1) : crossings[k].second;
        if (winding == 0) {
            continue;
        }
        const double from = std::ceil((crossings[k].first - x0) / step),
                     to = std::ceil((crossings[k + 1].first - x0) / step) - 1;
        for (int i = int(std::clamp(from, 0., double(count))); i <= std::min(to, count - 1.); ++i) {
            cells[i] = 1;
        }
    }
}
} // namespace prkos::terrainContact
