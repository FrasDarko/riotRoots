#include "prkos/geometry/contours.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace prkos::geometry {
Ring cornerCurve(WorldPoint before, WorldPoint at, WorldPoint after, double radiusM,
                 const CornerStyle& style) {
    auto toward = [&](WorldPoint other) {
        const double length = std::hypot(other.x - at.x, other.y - at.y),
                     t = length > 0. ? std::min(radiusM, style.edgeShare * length) / length : 0.;
        return WorldPoint{std::lerp(at.x, other.x, t), std::lerp(at.y, other.y, t)};
    };
    const auto from = toward(before), to = toward(after);
    Ring curve;
    curve.reserve(size_t(style.steps) + 1);
    for (int k = 0; k <= style.steps; ++k) {
        const double t = double(k) / style.steps, u = 1. - t;
        curve.push_back({u * u * from.x + 2. * u * t * at.x + t * t * to.x,
                         u * u * from.y + 2. * u * t * at.y + t * t * to.y});
    }
    return curve;
}
Ring roundCorners(const Ring& ring, std::span<const size_t> corners, double radiusM,
                  const CornerStyle& style) {
    if (radiusM <= 0. || corners.empty()) {
        return ring;
    }
    Ring out;
    const size_t n = ring.size();
    for (size_t i = 0; i < n; ++i) {
        const bool end = !style.closed && (i == 0 || i + 1 == n);
        if (end || std::ranges::find(corners, i) == corners.end()) {
            out.push_back(ring[i]);
            continue;
        }
        const auto curve = cornerCurve(ring[(i + n - 1) % n], ring[i], ring[(i + 1) % n], radiusM, style);
        out.insert(out.end(), curve.begin(), curve.end());
    }
    return out;
}
std::vector<Ring> boxOutlines(std::span<const Bounds> boxes, std::span<const Bounds> cutOut) {
    // The boxes' coordinates cut the plane into cells; a cell is solid when a box covers its middle and
    // no box cut out does.
    std::vector<double> xs, ys;
    for (const auto& list : {boxes, cutOut}) {
        for (const auto& b : list) {
            if (b.right > b.left && b.bottom > b.top) {
                xs.insert(xs.end(), {b.left, b.right});
                ys.insert(ys.end(), {b.top, b.bottom});
            }
        }
    }
    std::ranges::sort(xs);
    std::ranges::sort(ys);
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    if (xs.size() < 2 || ys.size() < 2) {
        return {};
    }
    const size_t nx = xs.size() - 1, ny = ys.size() - 1;
    std::vector<char> solid(nx * ny, 0);
    for (size_t j = 0; j < ny; ++j) {
        const double y = (ys[j] + ys[j + 1]) / 2;
        for (size_t i = 0; i < nx; ++i) {
            const double x = (xs[i] + xs[i + 1]) / 2;
            const auto covers = [&](const Bounds& b) {
                return x > b.left && x < b.right && y > b.top && y < b.bottom;
            };
            solid[j * nx + i] = std::ranges::any_of(boxes, covers) && std::ranges::none_of(cutOut, covers);
        }
    }
    const auto at = [&](long i, long j) {
        return i >= 0 && j >= 0 && size_t(i) < nx && size_t(j) < ny && solid[size_t(j) * nx + size_t(i)];
    };
    // Every side of a solid cell that faces an empty one is a boundary edge between two lattice points,
    // directed so that its cell lies on the right. Keyed by the lattice point it starts from.
    using Lattice = std::pair<long, long>; // (row, column): rows first, so a map walks top to bottom
    std::multimap<Lattice, Lattice> edges;
    for (long j = 0; j < long(ny); ++j) {
        for (long i = 0; i < long(nx); ++i) {
            if (!at(i, j)) {
                continue;
            }
            if (!at(i, j - 1)) {
                edges.emplace(Lattice{j, i}, Lattice{j, i + 1}); // top, left to right
            }
            if (!at(i + 1, j)) {
                edges.emplace(Lattice{j, i + 1}, Lattice{j + 1, i + 1}); // right side, downwards
            }
            if (!at(i, j + 1)) {
                edges.emplace(Lattice{j + 1, i + 1}, Lattice{j + 1, i}); // bottom, right to left
            }
            if (!at(i - 1, j)) {
                edges.emplace(Lattice{j + 1, i}, Lattice{j, i}); // left side, upwards
            }
        }
    }
    std::vector<Ring> rings;
    while (!edges.empty()) {
        // The first edge left starts at the top-left corner of a ring not yet traced.
        auto first = edges.begin();
        const Lattice start = first->first;
        std::vector<Lattice> loop{start};
        Lattice from = start, to = first->second;
        edges.erase(first);
        while (to != start) {
            loop.push_back(to);
            // Two boxes touching at a corner meet two edges here: turn towards the solid (right), so the
            // two stay apart. Row and column deltas: a right turn maps (dr, dc) to (dc, -dr).
            const long dr = to.first - from.first, dc = to.second - from.second;
            auto [next, last] = edges.equal_range(to);
            auto chosen = next;
            for (auto it = next; it != last; ++it) {
                if (it->second.first - to.first == dc && it->second.second - to.second == -dr) {
                    chosen = it;
                }
            }
            from = to;
            to = chosen->second;
            edges.erase(chosen);
        }
        // Keep only the corners: drop points where the direction does not change.
        Ring ring;
        const size_t n = loop.size();
        for (size_t k = 0; k < n; ++k) {
            const auto a = loop[(k + n - 1) % n], b = loop[k], c = loop[(k + 1) % n];
            const bool straight =
                (b.first - a.first) * (c.second - b.second) == (b.second - a.second) * (c.first - b.first);
            if (!straight) {
                ring.push_back({xs[size_t(b.second)], ys[size_t(b.first)]});
            }
        }
        // Start at the top-left corner: the smallest y, then the smallest x.
        const auto corner = std::ranges::min_element(
            ring, [](WorldPoint p, WorldPoint q) { return p.y < q.y || (p.y == q.y && p.x < q.x); });
        std::ranges::rotate(ring, corner);
        rings.push_back(std::move(ring));
    }
    std::ranges::sort(rings, [](const Ring& p, const Ring& q) {
        return p.front().y < q.front().y || (p.front().y == q.front().y && p.front().x < q.front().x);
    });
    return rings;
}
Ring smoothRing(std::span<const WorldPoint> controls, double stepM, std::vector<size_t>* stretches) {
    const size_t n = controls.size();
    if (stretches) {
        stretches->clear();
    }
    if (n < 3) {
        if (stretches) {
            for (size_t k = 0; k < n; ++k) {
                stretches->push_back(k);
            }
        }
        return {controls.begin(), controls.end()};
    }
    Ring out;
    size_t stretch = 0;
    auto add = [&](WorldPoint p) {
        if (out.empty() || !(out.back() == p)) {
            out.push_back(p);
            if (stretches) {
                stretches->push_back(stretch);
            }
        }
    };
    for (size_t k = 0; k < n; ++k) {
        stretch = k;
        // The stretch from the knot of point k to the knot of point k + 1.
        const auto p0 = controls[(k + n - 1) % n], p1 = controls[k], p2 = controls[(k + 1) % n],
                   p3 = controls[(k + 2) % n];
        const bool sameX = p0.x == p1.x && p1.x == p2.x && p2.x == p3.x;
        const bool sameY = p0.y == p1.y && p1.y == p2.y && p2.y == p3.y;
        const auto turn = [&](WorldPoint q) {
            return std::abs((p1.x - p0.x) * (q.y - p0.y) - (p1.y - p0.y) * (q.x - p0.x));
        };
        const double scale = std::max({std::abs(p3.x - p0.x), std::abs(p3.y - p0.y), 1e-9});
        const bool straight =
            sameX || sameY || (turn(p2) <= 1e-12 * scale * scale && turn(p3) <= 1e-12 * scale * scale);
        const double chord = std::hypot(p2.x - p1.x, p2.y - p1.y);
        const int steps = straight ? 1 : std::clamp(int(std::ceil(chord / stepM)), 2, 48);
        for (int j = 0; j < steps; ++j) {
            const double t = double(j) / steps, t2 = t * t, t3 = t2 * t, u = 1 - t;
            const double w0 = u * u * u / 6, w1 = (3 * t3 - 6 * t2 + 4) / 6,
                         w2 = (-3 * t3 + 3 * t2 + 3 * t + 1) / 6, w3 = t3 / 6;
            WorldPoint p{w0 * p0.x + w1 * p1.x + w2 * p2.x + w3 * p3.x,
                         w0 * p0.y + w1 * p1.y + w2 * p2.y + w3 * p3.y};
            if (sameX) {
                p.x = p1.x;
            }
            if (sameY) {
                p.y = p1.y;
            }
            add(p);
        }
    }
    if (out.size() > 1 && out.front() == out.back()) {
        out.pop_back();
        if (stretches) {
            stretches->pop_back();
        }
    }
    return out;
}
Ring simplifyRing(const Ring& ring, std::span<const double> tolerancesM) {
    const size_t n = ring.size();
    if (n < 4 || tolerancesM.size() != n) {
        return ring;
    }
    // Two points every outline keeps: the leftmost and the rightmost. Each half is then an open line.
    size_t left = 0, right = 0;
    for (size_t i = 1; i < n; ++i) {
        left = ring[i].x < ring[left].x ? i : left;
        right = ring[i].x > ring[right].x ? i : right;
    }
    if (left == right) {
        return ring;
    }
    std::vector<char> kept(n, 0);
    kept[left] = kept[right] = 1;
    // Stretches still to look at, from the first point to the second going on round the ring.
    std::vector<std::pair<size_t, size_t>> open{{left, right}, {right, left}};
    while (!open.empty()) {
        const auto [from, to] = open.back();
        open.pop_back();
        const WorldPoint a = ring[from], b = ring[to];
        const double dx = b.x - a.x, dy = b.y - a.y, length2 = dx * dx + dy * dy;
        size_t worst = n;
        double most = 1; // the square of a point's distance over its tolerance
        for (size_t i = (from + 1) % n; i != to; i = (i + 1) % n) {
            const double px = ring[i].x - a.x, py = ring[i].y - a.y;
            const double t = length2 > 0 ? std::clamp((px * dx + py * dy) / length2, 0., 1.) : 0.;
            const double ex = px - t * dx, ey = py - t * dy, e2 = ex * ex + ey * ey;
            const double tolerance = tolerancesM[i];
            const double share = tolerance > 0 ? e2 / (tolerance * tolerance) : INFINITY;
            if (share > most) {
                most = share;
                worst = i;
            }
        }
        if (worst != n) {
            kept[worst] = 1;
            open.push_back({from, worst});
            open.push_back({worst, to});
        }
    }
    Ring out;
    for (size_t i = 0; i < n; ++i) {
        if (kept[i]) {
            out.push_back(ring[i]);
        }
    }
    return out.size() >= 3 ? out : ring;
}
} // namespace prkos::geometry
