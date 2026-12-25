#include "prkos/geometry/polygonBooleans.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <unordered_map>

namespace prkos::geometry {
namespace {
/// Points closer than this are one point; a point closer than this to an edge lies on it, and the edge
/// is cut there. Coordinates computed from the same shapes in two ways differ by far less.
constexpr double touchM = 1e-6;
/// How far beside a piece of edge it is probed for what lies on either side, at most.
constexpr double probeM = 1e-8;

double cross(WorldPoint a, WorldPoint b) {
    return a.x * b.y - a.y * b.x;
}
double dot(WorldPoint a, WorldPoint b) {
    return a.x * b.x + a.y * b.y;
}
WorldPoint minus(WorldPoint a, WorldPoint b) {
    return {a.x - b.x, a.y - b.y};
}
/// An edge of an input, between two of its points.
struct Edge {
    size_t from, to; ///< Points.
    std::uint32_t label;
    bool second; ///< Of the second input.
};
/// Points of the inputs and the crossings found between their edges, with their merging.
struct Points {
    std::vector<WorldPoint> at;
    std::vector<bool> original;
    std::vector<size_t> parent;
    size_t add(WorldPoint p, bool input) {
        at.push_back(p);
        original.push_back(input);
        parent.push_back(at.size() - 1);
        return at.size() - 1;
    }
    size_t root(size_t i) {
        while (parent[i] != i) {
            i = parent[i] = parent[parent[i]];
        }
        return i;
    }
    // Merge points closer than touchM into the first of them.
    void merge() {
        constexpr double cell = 4 * touchM;
        std::unordered_map<std::uint64_t, std::vector<size_t>> grid;
        const auto key = [](std::int64_t x, std::int64_t y) {
            return (std::uint64_t(x) * 0x9E3779B97F4A7C15ull) ^ std::uint64_t(y);
        };
        for (size_t i = 0; i < at.size(); ++i) {
            const auto cx = std::int64_t(std::floor(at[i].x / cell)),
                       cy = std::int64_t(std::floor(at[i].y / cell));
            for (std::int64_t dx = -1; dx <= 1; ++dx) {
                for (std::int64_t dy = -1; dy <= 1; ++dy) {
                    const auto found = grid.find(key(cx + dx, cy + dy));
                    if (found == grid.end()) {
                        continue;
                    }
                    for (const auto j : found->second) {
                        if (std::abs(at[i].x - at[j].x) <= touchM && std::abs(at[i].y - at[j].y) <= touchM) {
                            const auto p = root(i), q = root(j);
                            parent[std::max(p, q)] = std::min(p, q);
                        }
                    }
                }
            }
            grid[key(cx, cy)].push_back(i);
        }
        for (size_t i = 0; i < at.size(); ++i) {
            const auto r = root(i);
            if (original[i]) {
                original[r] = true;
            }
        }
    }
};
/// Winding numbers of both inputs at a point, from horizontal strips of their edges.
struct Winding {
    const std::vector<Edge>& edges;
    const Points& points;
    double top{}, height = 1;
    std::vector<std::vector<size_t>> strips;
    Winding(const std::vector<Edge>& all, const Points& at) : edges(all), points(at) {
        if (edges.empty()) {
            return;
        }
        double low = std::numeric_limits<double>::infinity(), high = -low;
        for (const auto& e : edges) {
            for (const auto i : {e.from, e.to}) {
                low = std::min(low, points.at[i].y);
                high = std::max(high, points.at[i].y);
            }
        }
        const size_t count = std::clamp<size_t>(edges.size() / 2, 1, 2048);
        top = low;
        height = high > low ? (high - low) / double(count) : 1.;
        strips.resize(count);
        for (size_t k = 0; k < edges.size(); ++k) {
            const double y0 = points.at[edges[k].from].y, y1 = points.at[edges[k].to].y;
            if (y0 == y1) {
                continue; // a ray along it never crosses it
            }
            const auto first = strip(std::min(y0, y1)), last = strip(std::max(y0, y1));
            for (size_t s = first; s <= last; ++s) {
                strips[s].push_back(k);
            }
        }
    }
    size_t strip(double y) const {
        return std::min(strips.size() - 1, size_t(std::max(0., std::floor((y - top) / height))));
    }
    // The winding of the first and of the second input round `p`, by a ray to the right.
    std::pair<int, int> at(WorldPoint p) const {
        if (strips.empty() || p.y < top || p.y > top + height * double(strips.size())) {
            return {0, 0};
        }
        int first = 0, second = 0;
        for (const auto k : strips[strip(p.y)]) {
            const auto& e = edges[k];
            const auto a = points.at[e.from], b = points.at[e.to];
            if ((a.y > p.y) == (b.y > p.y)) {
                continue;
            }
            const double x = a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y);
            if (x > p.x) {
                (e.second ? second : first) += b.y > a.y ? 1 : -1;
            }
        }
        return {first, second};
    }
};
/// A point where an edge is cut, as a share of its length.
struct Split {
    double t;
    size_t point;
};
/// Finds where the edges cross or touch, through a grid of their boxes.
void findCrossings(const std::vector<Edge>& edges, Points& points, std::vector<std::vector<Split>>& splits) {
    if (edges.size() < 2) {
        return;
    }
    double left = std::numeric_limits<double>::infinity(), right = -left, top = left, bottom = -left;
    for (const auto& e : edges) {
        for (const auto i : {e.from, e.to}) {
            left = std::min(left, points.at[i].x);
            right = std::max(right, points.at[i].x);
            top = std::min(top, points.at[i].y);
            bottom = std::max(bottom, points.at[i].y);
        }
    }
    const size_t side = std::clamp<size_t>(size_t(std::sqrt(double(edges.size()))), 1, 512);
    const double w = right > left ? (right - left) / double(side) : 1.,
                 h = bottom > top ? (bottom - top) / double(side) : 1.;
    const auto column = [&](double x) {
        return std::min(side - 1, size_t(std::max(0., std::floor((x - left) / w))));
    };
    const auto row = [&](double y) {
        return std::min(side - 1, size_t(std::max(0., std::floor((y - top) / h))));
    };
    std::vector<std::vector<size_t>> cells(side * side);
    struct Box {
        size_t c0, c1, r0, r1;
    };
    std::vector<Box> boxes(edges.size());
    for (size_t k = 0; k < edges.size(); ++k) {
        const auto a = points.at[edges[k].from], b = points.at[edges[k].to];
        boxes[k] = {column(std::min(a.x, b.x) - touchM), column(std::max(a.x, b.x) + touchM),
                    row(std::min(a.y, b.y) - touchM), row(std::max(a.y, b.y) + touchM)};
        for (size_t r = boxes[k].r0; r <= boxes[k].r1; ++r) {
            for (size_t c = boxes[k].c0; c <= boxes[k].c1; ++c) {
                cells[r * side + c].push_back(k);
            }
        }
    }
    const auto split = [&](size_t edge, double t, size_t point) { splits[edge].push_back({t, point}); };
    std::vector<size_t> seen(edges.size(), SIZE_MAX);
    for (size_t i = 0; i < edges.size(); ++i) {
        for (size_t r = boxes[i].r0; r <= boxes[i].r1; ++r) {
            for (size_t c = boxes[i].c0; c <= boxes[i].c1; ++c) {
                for (const auto j : cells[r * side + c]) {
                    if (j <= i || seen[j] == i) {
                        continue;
                    }
                    seen[j] = i;
                    const auto &e = edges[i], &f = edges[j];
                    const auto a = points.at[e.from], b = points.at[e.to], c0 = points.at[f.from],
                               d = points.at[f.to];
                    if (std::max(a.x, b.x) + touchM < std::min(c0.x, d.x) ||
                        std::max(c0.x, d.x) + touchM < std::min(a.x, b.x) ||
                        std::max(a.y, b.y) + touchM < std::min(c0.y, d.y) ||
                        std::max(c0.y, d.y) + touchM < std::min(a.y, b.y)) {
                        continue;
                    }
                    const auto rr = minus(b, a), s = minus(d, c0), q = minus(c0, a);
                    const double lr = std::hypot(rr.x, rr.y), ls = std::hypot(s.x, s.y);
                    // An end of one that lies on the other cuts it there.
                    for (const auto end : {f.from, f.to}) {
                        const auto v = minus(points.at[end], a);
                        const double t = dot(v, rr) / (lr * lr);
                        if (std::abs(cross(rr, v)) / lr <= touchM && t * lr > touchM &&
                            (1 - t) * lr > touchM) {
                            split(i, t, end);
                        }
                    }
                    for (const auto end : {e.from, e.to}) {
                        const auto v = minus(points.at[end], c0);
                        const double u = dot(v, s) / (ls * ls);
                        if (std::abs(cross(s, v)) / ls <= touchM && u * ls > touchM &&
                            (1 - u) * ls > touchM) {
                            split(j, u, end);
                        }
                    }
                    const double den = cross(rr, s);
                    if (std::abs(den) <= 1e-12 * lr * ls) {
                        continue; // parallel: they meet only where an end lies on the other
                    }
                    const double t = cross(q, s) / den, u = cross(q, rr) / den;
                    const double tt = touchM / lr, tu = touchM / ls;
                    if (t < -tt || t > 1 + tt || u < -tu || u > 1 + tu) {
                        continue;
                    }
                    const size_t endE = t <= tt ? e.from : t >= 1 - tt ? e.to : SIZE_MAX;
                    const size_t endF = u <= tu ? f.from : u >= 1 - tu ? f.to : SIZE_MAX;
                    if (endE != SIZE_MAX && endF != SIZE_MAX) {
                        continue; // they share an end, or ends a micrometre apart: merged later
                    }
                    if (endE != SIZE_MAX) {
                        split(j, u, endE);
                    } else if (endF != SIZE_MAX) {
                        split(i, t, endF);
                    } else {
                        const auto p = points.add({a.x + t * rr.x, a.y + t * rr.y}, false);
                        split(i, t, p);
                        split(j, u, p);
                    }
                }
            }
        }
    }
}
/// A piece of an input edge kept in the result, solid on its right.
struct Piece {
    size_t from, to;
    std::uint32_t label;
};
// Remove points where the ring runs straight on with the same label.
void simplify(LabelledRing& ring) {
    bool changed = true;
    while (changed && ring.ring.size() > 3) {
        changed = false;
        const size_t n = ring.ring.size();
        for (size_t k = 0; k < n && ring.ring.size() > 3; ++k) {
            const size_t m = ring.ring.size();
            const size_t i = k % m, before = (i + m - 1) % m, after = (i + 1) % m;
            const auto p = ring.ring[before], c = ring.ring[i], q = ring.ring[after];
            const auto u = minus(c, p), v = minus(q, c);
            const double lu = std::hypot(u.x, u.y), lv = std::hypot(v.x, v.y);
            if (ring.labels[before] != ring.labels[i] || std::abs(cross(u, v)) > 1e-12 * lu * lv ||
                dot(u, v) <= 0) {
                continue;
            }
            ring.ring.erase(ring.ring.begin() + long(i));
            ring.labels.erase(ring.labels.begin() + long(i));
            ring.crossings.erase(ring.crossings.begin() + long(i));
            changed = true;
        }
    }
}
double ringArea(const Ring& ring) {
    double sum = 0;
    for (size_t k = 0; k < ring.size(); ++k) {
        sum += cross(ring[k], ring[(k + 1) % ring.size()]);
    }
    return sum / 2;
}
} // namespace

LabelledRing labelled(Ring ring, std::uint32_t label) {
    LabelledRing result{std::move(ring), {}, {}};
    result.labels.assign(result.ring.size(), label);
    return result;
}

std::vector<LabelledRing> combine(std::span<const LabelledRing> a, std::span<const LabelledRing> b,
                                  BooleanOp op) {
    Points points;
    std::vector<Edge> edges;
    for (const bool second : {false, true}) {
        for (const auto& ring : second ? b : a) {
            const size_t n = ring.ring.size();
            if (n < 3) {
                continue;
            }
            const size_t first = points.at.size();
            for (const auto p : ring.ring) {
                points.add(p, true);
            }
            for (size_t k = 0; k < n; ++k) {
                const auto p = ring.ring[k], q = ring.ring[(k + 1) % n];
                if (std::hypot(q.x - p.x, q.y - p.y) > touchM) {
                    edges.push_back({first + k, first + (k + 1) % n, ring.labels[k], second});
                }
            }
        }
    }
    std::vector<std::vector<Split>> splits(edges.size());
    findCrossings(edges, points, splits);
    points.merge();
    // The edges cut where they cross or touch, between merged points: the arrangement the result is
    // taken from, and what it is probed against, so that both agree on which side of a cut edge lies what.
    std::vector<Edge> cut;
    for (size_t k = 0; k < edges.size(); ++k) {
        auto& cuts = splits[k];
        cuts.push_back({0., edges[k].from});
        cuts.push_back({1., edges[k].to});
        std::ranges::sort(cuts, [](const Split& p, const Split& q) {
            return p.t < q.t || (p.t == q.t && p.point < q.point);
        });
        size_t last = points.root(cuts.front().point);
        for (size_t c = 1; c < cuts.size(); ++c) {
            const size_t next = points.root(cuts[c].point);
            if (next != last) {
                cut.push_back({last, next, edges[k].label, edges[k].second});
                last = next;
            }
        }
    }
    const Winding winding(cut, points);
    // Nothing of an input lies outside the box round it, and an intersection lies in both boxes, a
    // difference in the first: a small box cut out of a large region asks about few points.
    constexpr double infinity = std::numeric_limits<double>::infinity();
    std::array<Bounds, 2> boxes;
    boxes.fill({infinity, -infinity, infinity, -infinity});
    for (const auto& edge : cut) {
        auto& box = boxes[edge.second];
        for (const auto i : {edge.from, edge.to}) {
            const auto p = points.at[i];
            box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
                   std::max(box.bottom, p.y)};
        }
    }
    const auto outside = [](const Bounds& box, WorldPoint p) {
        return p.x < box.left - touchM || p.x > box.right + touchM || p.y < box.top - touchM ||
               p.y > box.bottom + touchM;
    };
    const auto inside = [&](WorldPoint p) {
        if ((op != BooleanOp::Union && outside(boxes[0], p)) ||
            (op == BooleanOp::Intersection && outside(boxes[1], p))) {
            return false;
        }
        const auto [first, second] = winding.at(p);
        const bool inA = first != 0, inB = second != 0;
        return op == BooleanOp::Union ? inA || inB : op == BooleanOp::Difference ? inA && !inB : inA && inB;
    };
    // Every piece of every edge, kept where the result lies on one side of it only.
    std::vector<Piece> pieces;
    std::unordered_map<std::uint64_t, bool> kept;
    for (const auto& piece : cut) {
        const auto p = points.at[piece.from], q = points.at[piece.to];
        const double dx = q.x - p.x, dy = q.y - p.y, length = std::hypot(dx, dy);
        const WorldPoint middle{(p.x + q.x) / 2, (p.y + q.y) / 2};
        // The solid of a ring lies on the right of its edges: (-dy, dx) on screen. A short piece is
        // probed nearer: what lies beside it may be no further away than it is long.
        const double probe = std::min(probeM, length / 4);
        const WorldPoint toRight{-dy / length * probe, dx / length * probe};
        const bool right = inside({middle.x + toRight.x, middle.y + toRight.y}),
                   left = inside({middle.x - toRight.x, middle.y - toRight.y});
        if (right != left) {
            const auto from = right ? piece.from : piece.to, to = right ? piece.to : piece.from;
            const auto key = (std::uint64_t(from) << 32) ^ std::uint64_t(to);
            if (kept.emplace(key, true).second) {
                pieces.push_back({from, to, piece.label});
            }
        }
    }
    // Chain the pieces into rings. Where several leave one point, the ring keeps to the solid it has on
    // its right: the piece first met turning from the way back towards that side.
    std::vector<std::vector<size_t>> leaving(points.at.size());
    for (size_t k = 0; k < pieces.size(); ++k) {
        leaving[pieces[k].from].push_back(k);
    }
    std::vector<bool> used(pieces.size(), false);
    std::vector<LabelledRing> result;
    for (size_t start = 0; start < pieces.size(); ++start) {
        if (used[start]) {
            continue;
        }
        std::vector<size_t> chain;
        size_t current = start;
        bool closed = false;
        while (true) {
            used[current] = true;
            chain.push_back(current);
            const auto& piece = pieces[current];
            if (piece.to == pieces[start].from) {
                closed = true;
                break;
            }
            const auto p = points.at[piece.from], q = points.at[piece.to];
            const WorldPoint back{p.x - q.x, p.y - q.y};
            size_t best = SIZE_MAX;
            double bestAngle = std::numeric_limits<double>::infinity();
            for (const auto k : leaving[piece.to]) {
                if (used[k]) {
                    continue;
                }
                const auto r = points.at[pieces[k].to];
                const WorldPoint out{r.x - q.x, r.y - q.y};
                double angle = std::atan2(-cross(back, out), dot(back, out));
                if (angle <= 1e-12) {
                    angle += 2 * std::numbers::pi;
                }
                if (angle < bestAngle) {
                    bestAngle = angle;
                    best = k;
                }
            }
            if (best == SIZE_MAX) {
                break; // not closed: left out
            }
            current = best;
        }
        if (!closed || chain.size() < 3) {
            continue;
        }
        LabelledRing ring;
        for (const auto k : chain) {
            ring.ring.push_back(points.at[pieces[k].from]);
            ring.labels.push_back(pieces[k].label);
            ring.crossings.push_back(!points.original[pieces[k].from]);
        }
        simplify(ring);
        if (ring.ring.size() >= 3 && std::abs(ringArea(ring.ring)) > touchM * touchM) {
            result.push_back(std::move(ring));
        }
    }
    return result;
}

namespace {
/// How much of the winding of `ring` round `p` the edges crossing the line to its right add (non-zero rule).
int windingOf(const Ring& r, WorldPoint p) {
    int winding = 0;
    for (size_t k = 0; k < r.size(); ++k) {
        const auto a = r[k], b = r[(k + 1) % r.size()];
        if ((a.y > p.y) == (b.y > p.y)) {
            continue;
        }
        if (a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y) > p.x) {
            winding += b.y > a.y ? 1 : -1;
        }
    }
    return winding;
}
} // namespace

bool covers(std::span<const LabelledRing> region, WorldPoint p) {
    int winding = 0;
    for (const auto& ring : region) {
        winding += windingOf(ring.ring, p);
    }
    return winding != 0;
}

double area(std::span<const LabelledRing> region) {
    double sum = 0;
    for (const auto& ring : region) {
        sum += ringArea(ring.ring);
    }
    return sum;
}

namespace {
/// Adds to `found` where the segment from `a` to `b` (`r` = b - a, `lr` its length, above touchM) crosses the
/// edges of a ring, as shares of its length, inside it.
void crossingsWith(WorldPoint a, WorldPoint r, double lr, const Ring& points, std::vector<double>& found) {
    const auto add = [&](double t) {
        if (t * lr > touchM && (1 - t) * lr > touchM) {
            found.push_back(t);
        }
    };
    for (size_t k = 0; k < points.size(); ++k) {
        const auto c = points[k], d = points[(k + 1) % points.size()];
        const auto s = minus(d, c), q = minus(c, a);
        const double ls = std::hypot(s.x, s.y);
        if (ls <= touchM) {
            continue;
        }
        const double den = cross(r, s);
        if (std::abs(den) <= 1e-12 * lr * ls) {
            if (std::abs(cross(r, q)) / lr <= touchM) {
                add(dot(minus(c, a), r) / (lr * lr));
                add(dot(minus(d, a), r) / (lr * lr));
            }
            continue;
        }
        const double t = cross(q, s) / den, u = cross(q, r) / den;
        if (u >= -touchM / ls && u <= 1 + touchM / ls) {
            add(t);
        }
    }
}
/// Sorts the shares and keeps one of those closer than touchM along a segment `lr` long.
void ordered(std::vector<double>& found, double lr) {
    std::sort(found.begin(), found.end());
    found.erase(
        std::unique(found.begin(), found.end(), [&](double p, double q) { return (q - p) * lr <= touchM; }),
        found.end());
}
/// What the boxes of SegmentCutter are grown by. Everything crossingsWith() finds lies within touchM of both
/// the segment and the ring's edges, and the winding of a ring round a point this far outside its box adds up
/// to nothing even with its last bits rounded: the margin only has to be far larger than touchM.
constexpr double boxMarginM = 1e-4;
bool overlaps(const Bounds& a, const Bounds& b) {
    return a.left <= b.right && b.left <= a.right && a.top <= b.bottom && b.top <= a.bottom;
}
} // namespace

std::vector<double> crossingsAlong(WorldPoint a, WorldPoint b, std::span<const LabelledRing> region) {
    std::vector<double> found;
    const auto r = minus(b, a);
    const double lr = std::hypot(r.x, r.y);
    if (lr <= touchM) {
        return found;
    }
    for (const auto& ring : region) {
        crossingsWith(a, r, lr, ring.ring, found);
    }
    ordered(found, lr);
    return found;
}

SegmentCutter::SegmentCutter(std::span<const LabelledRing> rings) : region(rings) {
    boxes.reserve(region.size());
    for (const auto& ring : region) {
        Bounds box{std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
                   std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
        for (const auto p : ring.ring) {
            box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
                   std::max(box.bottom, p.y)};
        }
        boxes.push_back(
            {box.left - boxMarginM, box.right + boxMarginM, box.top - boxMarginM, box.bottom + boxMarginM});
    }
}

const std::vector<double>& SegmentCutter::cut(WorldPoint a, WorldPoint b) {
    const Bounds segment{std::min(a.x, b.x), std::max(a.x, b.x), std::min(a.y, b.y), std::max(a.y, b.y)};
    near.clear();
    for (size_t k = 0; k < boxes.size(); ++k) {
        if (overlaps(boxes[k], segment)) {
            near.push_back(k);
        }
    }
    shares.clear();
    const auto r = minus(b, a);
    const double lr = std::hypot(r.x, r.y);
    if (lr > touchM) {
        for (const auto k : near) {
            crossingsWith(a, r, lr, region[k].ring, shares);
        }
        ordered(shares, lr);
    }
    shares.insert(shares.begin(), 0.);
    shares.push_back(1.);
    return shares;
}

RegionIndex::RegionIndex(std::span<const LabelledRing> region, double row) {
    for (const auto& ring : region) {
        add(ring.ring);
    }
    sort(row);
}

RegionIndex::RegionIndex(std::span<const Ring> rings, double row) {
    for (const auto& ring : rings) {
        add(ring);
    }
    sort(row);
}

void RegionIndex::add(const Ring& r) {
    for (size_t k = 0; k < r.size(); ++k) {
        edges.push_back({r[k], r[(k + 1) % r.size()]});
    }
}

void RegionIndex::sort(double row) {
    if (edges.empty()) {
        return;
    }
    top = std::numeric_limits<double>::infinity();
    bottom = -top;
    for (const auto& e : edges) {
        top = std::min(top, e.a.y);
        bottom = std::max(bottom, e.a.y);
    }
    // A very tall region gets taller rows rather than a huge table.
    constexpr double mostRows = 1 << 16;
    rowM = std::max(row, (bottom - top) / mostRows);
    rows.resize(size_t((bottom - top) / rowM) + 1);
    const auto rowOf = [&](double y) {
        return std::min(size_t(std::max(0., (y - top) / rowM)), rows.size() - 1);
    };
    for (size_t e = 0; e < edges.size(); ++e) {
        const auto [low, high] = std::minmax(edges[e].a.y, edges[e].b.y);
        for (auto r = rowOf(low); r <= rowOf(high); ++r) {
            rows[r].push_back(std::uint32_t(e));
        }
    }
}

const std::vector<std::uint32_t>* RegionIndex::rowAt(double y) const {
    // Both rules count an edge only where it spans the point's height, low <= y < high: it is in that row,
    // and no edge spans a height outside the rings' own.
    if (rows.empty() || !(y >= top && y <= bottom)) {
        return nullptr;
    }
    return &rows[std::min(size_t(std::max(0., (y - top) / rowM)), rows.size() - 1)];
}

bool RegionIndex::covers(WorldPoint p) const {
    const auto* row = rowAt(p.y);
    int winding = 0;
    for (size_t i = 0; row && i < row->size(); ++i) {
        const auto [a, b] = edges[(*row)[i]];
        if ((a.y > p.y) == (b.y > p.y)) {
            continue;
        }
        // The test of windingOf(), operation for operation.
        if (a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y) > p.x) {
            winding += b.y > a.y ? 1 : -1;
        }
    }
    return winding != 0;
}

bool RegionIndex::evenOdd(WorldPoint p) const {
    const auto* row = rowAt(p.y);
    bool hit = false;
    for (size_t i = 0; row && i < row->size(); ++i) {
        const auto [a, b] = edges[(*row)[i]];
        // The test of prkos::insidePolygon(), operation for operation.
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) {
            hit = !hit;
        }
    }
    return hit;
}

bool SegmentCutter::covers(WorldPoint p) const {
    int winding = 0;
    for (const auto k : near) {
        const auto& box = boxes[k];
        if (p.x >= box.left && p.x <= box.right && p.y >= box.top && p.y <= box.bottom) {
            winding += windingOf(region[k].ring, p);
        }
    }
    return winding != 0;
}
} // namespace prkos::geometry
