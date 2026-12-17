#include "prkos/geometry/solidCuts.hpp"
#include "prkos/geometry/polygonChecks.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <utility>

namespace prkos::geometry {
namespace {
bool inside(Bounds b, WorldPoint p) {
    return p.x > b.left && p.x < b.right && p.y > b.top && p.y < b.bottom;
}
WorldPoint middle(WorldPoint a, WorldPoint b) {
    return {(a.x + b.x) * .5, (a.y + b.y) * .5};
}
template <class Visit> void forEachEdge(const SolidRegion& solid, Visit visit) {
    auto ring = [&](const Ring& points) {
        if (points.empty()) {
            return;
        }
        auto a = points.back();
        for (auto b : points) {
            visit(a, b);
            a = b;
        }
    };
    ring(solid.exterior);
    std::ranges::for_each(solid.holes, ring);
}
double area(const Ring& ring) {
    double sum = 0.;
    auto a = ring.back();
    for (auto b : ring) {
        sum += a.x * b.y - b.x * a.y;
        a = b;
    }
    return std::abs(sum) * .5;
}
// Does the open part of segment a-b pass through the open box? (Liang-Barsky clipping.)
bool passes(WorldPoint a, WorldPoint b, Bounds box) {
    const double dx = b.x - a.x, dy = b.y - a.y;
    double t0 = 0., t1 = 1.;
    auto clip = [&](double p, double q) { // keeps the t where p * t <= q
        if (p == 0.) {
            return q >= 0.;
        }
        if (p < 0.) {
            t0 = std::max(t0, q / p);
        } else {
            t1 = std::min(t1, q / p);
        }
        return t0 <= t1;
    };
    if (!clip(-dx, a.x - box.left) || !clip(dx, box.right - a.x) || !clip(-dy, a.y - box.top) ||
        !clip(dy, box.bottom - a.y) || t1 <= t0) {
        return false;
    }
    const double t = (t0 + t1) * .5;
    return inside(box, {a.x + t * dx, a.y + t * dy});
}
// Nudge each side of the box outwards until no vertex lies on its line. Then no edge runs along a
// side and every crossing is a proper one: the cut moves by a fraction of a micrometre at most.
Bounds clearOfVertices(const SolidRegion& solid, Bounds box) {
    auto clear = [&](double value, bool vertical, double step) {
        for (int attempt = 0; attempt < 64; ++attempt) {
            bool onLine = false;
            forEachEdge(solid, [&](WorldPoint, WorldPoint p) {
                onLine |= std::abs((vertical ? p.x : p.y) - value) < 1e-9;
            });
            if (!onLine) {
                break;
            }
            value += step;
        }
        return value;
    };
    return {clear(box.left, true, -1e-7), clear(box.right, true, 1e-7), clear(box.top, false, -1e-7),
            clear(box.bottom, false, 1e-7)};
}
} // namespace

bool overlaps(const SolidRegion& solid, Bounds box) {
    const auto r = solid.bounds;
    if (box.left >= r.right || box.right <= r.left || box.top >= r.bottom || box.bottom <= r.top) {
        return false;
    }
    bool found = false;
    forEachEdge(solid,
                [&](WorldPoint a, WorldPoint b) { found = found || inside(box, b) || passes(a, b, box); });
    return found || solid.contains({(box.left + box.right) * .5, (box.top + box.bottom) * .5});
}

std::optional<std::vector<SolidRegion>> cutBox(const SolidRegion& solid, Bounds requested) {
    const Bounds box = clearOfVertices(solid, requested);
    // The sides run clockwise on screen: top left to right, right top to bottom, bottom right to
    // left, left bottom to top. Each records where outline edges cross it.
    const std::array<WorldPoint, 4> corner{
        {{box.left, box.top}, {box.right, box.top}, {box.right, box.bottom}, {box.left, box.bottom}}};
    std::array<std::vector<std::pair<double, WorldPoint>>, 4> crossings;
    std::vector<std::pair<WorldPoint, WorldPoint>> kept;

    // 1. Outline edges, split where they cross the box; the pieces outside it stay.
    forEachEdge(solid, [&](WorldPoint a, WorldPoint b) {
        std::vector<std::pair<double, WorldPoint>> stations{{0., a}, {1., b}};
        for (size_t side = 0; side < 4; ++side) {
            const bool vertical = side % 2 == 1;
            const double line = side == 0   ? box.top
                                : side == 1 ? box.right
                                : side == 2 ? box.bottom
                                            : box.left;
            const double from = vertical ? a.x : a.y, to = vertical ? b.x : b.y;
            if ((from < line) == (to < line)) {
                continue;
            }
            const double t = (line - from) / (to - from);
            const WorldPoint hit =
                vertical ? WorldPoint{line, a.y + t * (b.y - a.y)} : WorldPoint{a.x + t * (b.x - a.x), line};
            const double along = vertical ? hit.y : hit.x;
            if (along <= (vertical ? box.top : box.left) || along >= (vertical ? box.bottom : box.right)) {
                continue; // crosses the line beside the box
            }
            stations.emplace_back(t, hit);
            crossings[side].emplace_back(along, hit);
        }
        std::ranges::sort(stations, {}, &std::pair<double, WorldPoint>::first);
        for (size_t i = 1; i < stations.size(); ++i) {
            if (!inside(box, middle(stations[i - 1].second, stations[i].second))) {
                kept.emplace_back(stations[i - 1].second, stations[i].second);
            }
        }
    });
    // 2. Box sides, split at the same points; the pieces inside the solid become new faces.
    for (size_t side = 0; side < 4; ++side) {
        const bool vertical = side % 2 == 1;
        const auto from = corner[side], to = corner[(side + 1) % 4];
        auto& stations = crossings[side];
        stations.emplace_back(vertical ? from.y : from.x, from);
        stations.emplace_back(vertical ? to.y : to.x, to);
        std::ranges::sort(stations, {}, &std::pair<double, WorldPoint>::first);
        for (size_t i = 1; i < stations.size(); ++i) {
            if (solid.contains(middle(stations[i - 1].second, stations[i].second))) {
                kept.emplace_back(stations[i - 1].second, stations[i].second);
            }
        }
    }
    // 3. Join the pieces into rings. Shared points are the very same values, so equality is exact.
    using Key = std::pair<double, double>;
    std::map<Key, std::vector<Key>> links;
    for (const auto& [a, b] : kept) {
        const Key p{a.x, a.y}, q{b.x, b.y};
        if (p == q) {
            continue;
        }
        links[p].push_back(q);
        links[q].push_back(p);
    }
    if (std::ranges::any_of(links, [](const auto& entry) { return entry.second.size() != 2; })) {
        return std::nullopt; // edges meet at a point inside the cut: leave the region whole
    }
    std::vector<Ring> rings;
    std::map<Key, bool> visited;
    for (const auto& [start, unused] : links) {
        if (visited[start]) {
            continue;
        }
        Ring ring;
        Key at = start, previous = start;
        do {
            visited[at] = true;
            ring.push_back({at.first, at.second});
            const auto& next = links.at(at);
            const Key step = next.front() == previous ? next.back() : next.front();
            previous = at;
            at = step;
        } while (at != start && ring.size() <= links.size());
        if (ring.size() >= 3 && area(ring) > 1e-9) {
            rings.push_back(std::move(ring));
        }
    }
    // 4. A ring inside an even number of others is an outline, inside an odd number a hole of the
    //    smallest outline around it.
    std::vector<size_t> depth(rings.size());
    for (size_t i = 0; i < rings.size(); ++i) {
        for (size_t j = 0; j < rings.size(); ++j) {
            depth[i] += i != j && insidePolygon(rings[i].front(), rings[j]);
        }
    }
    std::vector<size_t> outlines;
    for (size_t i = 0; i < rings.size(); ++i) {
        if (depth[i] % 2 == 0) {
            outlines.push_back(i);
        }
    }
    std::ranges::sort(outlines, [&](size_t a, size_t b) { return area(rings[a]) > area(rings[b]); });
    std::vector<std::vector<Ring>> holes(rings.size());
    for (size_t i = 0; i < rings.size(); ++i) {
        if (depth[i] % 2 == 0) {
            continue;
        }
        // Outlines are sorted large to small: the last one that contains the hole is the closest.
        std::optional<size_t> owner;
        for (auto o : outlines) {
            if (depth[o] + 1 == depth[i] && insidePolygon(rings[i].front(), rings[o])) {
                owner = o;
            }
        }
        if (!owner) {
            return std::nullopt;
        }
        holes[*owner].push_back(std::move(rings[i]));
    }
    std::vector<SolidRegion> result;
    for (auto o : outlines) {
        result.push_back(solidRegion(std::move(rings[o]), std::move(holes[o])));
    }
    return result;
}
} // namespace prkos::geometry
