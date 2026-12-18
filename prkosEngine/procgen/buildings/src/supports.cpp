#include "prkos/procgen/buildings/supports.hpp"
#include "prkos/geometry/polygonBooleans.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>

namespace prkos::buildings {
namespace {
WorldPoint plus(WorldPoint a, WorldPoint b) {
    return {a.x + b.x, a.y + b.y};
}
WorldPoint minus(WorldPoint a, WorldPoint b) {
    return {a.x - b.x, a.y - b.y};
}
WorldPoint times(WorldPoint a, double s) {
    return {a.x * s, a.y * s};
}
double length(WorldPoint v) {
    return std::hypot(v.x, v.y);
}
// The widths of the ribs of a bridge with anchors 15 and 10 m down on a span of 96 m (the left and the
// right side), for a rib width of 0.36 m.
struct BridgeWidths {
    double ga, ab, bc, slab, bd, af, fe;
};
constexpr BridgeWidths deepSide{.62, .90, .70, .34, .42, .53, .48};
constexpr BridgeWidths shallowSide{.61, .80, .65, .34, .36, .52, .44};
constexpr double deepShare = 15. / 96, shallowShare = 10. / 96;

BridgeWidths bridgeWidths(double heightM, double spanM, double scale) {
    const double t = std::clamp((heightM / spanM - shallowShare) / (deepShare - shallowShare), 0., 1.);
    auto mix = [&](double deep, double shallow) { return (shallow + (deep - shallow) * t) * scale; };
    return {mix(deepSide.ga, shallowSide.ga), mix(deepSide.ab, shallowSide.ab),
            mix(deepSide.bc, shallowSide.bc), mix(deepSide.slab, shallowSide.slab),
            mix(deepSide.bd, shallowSide.bd), mix(deepSide.af, shallowSide.af),
            mix(deepSide.fe, shallowSide.fe)};
}
double faceAt(const Cliff& cliff, double depth) {
    return cliff.face ? cliff.face(depth) : 0.;
}
size_t add(SupportGraph& graph, WorldPoint at) {
    graph.nodes.push_back(at);
    return graph.nodes.size() - 1;
}
void rib(SupportGraph& graph, size_t a, size_t b, double width) {
    graph.edges.push_back({a, b, width});
}

void growTree(SupportGraph& graph, size_t from, std::span<const SupportArea> areas, double rib, bool first) {
    const size_t n = areas.size();
    double middles = 0, lowest = -1e300;
    for (const auto& area : areas) {
        middles += (area.left + area.right) / 2;
        lowest = std::max(lowest, area.contactY);
    }
    const double x = middles / double(n);
    const auto p = graph.nodes[from];
    const double alpha = first ? .15 : .85, beta = n > 1 ? .58 : .40;
    const size_t fork = add(graph, {p.x + alpha * (x - p.x), lowest + beta * (p.y - lowest)});
    buildings::rib(graph, from, fork, 1.55 * rib * std::sqrt(double(n)));
    if (n > 1) {
        const size_t half = n / 2;
        growTree(graph, fork, areas.first(half), rib, false);
        growTree(graph, fork, areas.subspan(half), rib, false);
        return;
    }
    const auto& area = areas.front();
    const double w = area.right - area.left, middle = (area.left + area.right) / 2, y = area.contactY;
    const size_t left = add(graph, {middle - .31 * w, y}), right = add(graph, {middle + .31 * w, y});
    graph.contacts.insert(graph.contacts.end(), {left, right});
    buildings::rib(graph, fork, left, rib);
    buildings::rib(graph, fork, right, rib);
    buildings::rib(graph, left, right, .8 * rib);
    // The outer ribs run on under the slab, but stop inside its free ends.
    const double inset = .4 * rib + .1;
    const double outLeft = std::max(middle - .45 * w, area.slabLeft + inset),
                 outRight = std::min(middle + .45 * w, area.slabRight - inset);
    if (outLeft < middle - .31 * w - .2 * rib) {
        const size_t end = add(graph, {outLeft, y});
        graph.contacts.push_back(end);
        buildings::rib(graph, end, left, .8 * rib);
    }
    if (outRight > middle + .31 * w + .2 * rib) {
        const size_t end = add(graph, {outRight, y});
        graph.contacts.push_back(end);
        buildings::rib(graph, right, end, .8 * rib);
    }
}

// --- The outline (supportOutline) ---

WorldPoint normalOf(WorldPoint v) {
    return {-v.y, v.x};
}
struct Out {
    size_t edge, other;
    WorldPoint direction;
    double length, half;
};
struct Sector {
    WorldPoint a, b;   ///< The ends of its offset edges at the node: A and B.
    WorldPoint p1, p2; ///< The inner control points of its curve; P0 and P3 below.
    WorldPoint p0, p3;
    bool fits = true; ///< Whether the curve has room (u < s and v < t).
};
std::vector<std::vector<Out>> outsOf(const SupportGraph& graph, const std::vector<bool>& removed) {
    std::vector<std::vector<Out>> outs(graph.nodes.size());
    for (size_t e = 0; e < graph.edges.size(); ++e) {
        if (removed[e]) {
            continue;
        }
        const auto& edge = graph.edges[e];
        const auto d = minus(graph.nodes[edge.to], graph.nodes[edge.from]);
        const double l = length(d);
        if (!(l > 1e-9) || edge.from == edge.to) {
            continue;
        }
        const WorldPoint unit = times(d, 1 / l);
        outs[edge.from].push_back({e, edge.to, unit, l, edge.widthM / 2});
        outs[edge.to].push_back({e, edge.from, times(unit, -1), l, edge.widthM / 2});
    }
    for (auto& list : outs) {
        std::ranges::sort(list, {}, [](const Out& o) { return std::atan2(o.direction.y, o.direction.x); });
    }
    return outs;
}
// The curve closing the space from rib `a` to the next rib `b` round node `o`.
/// Two ribs from a node whose directions' dot product is below this run nearly straight on.
constexpr double straightOn = -.95;
Sector sectorOf(WorldPoint o, const Out& a, const Out& b, bool single) {
    Sector s;
    if (single) {
        // A free end: a round cap over the end of the rib.
        s.a = s.p0 = plus(o, times(normalOf(a.direction), a.half));
        s.b = s.p3 = minus(o, times(normalOf(a.direction), a.half));
        s.p1 = minus(s.p0, times(a.direction, 4 * a.half / 3));
        s.p2 = minus(s.p3, times(a.direction, 4 * a.half / 3));
        return s;
    }
    const auto u1 = a.direction, u2 = b.direction;
    const double c = u1.x * u2.y - u1.y * u2.x, q = u1.x * u2.x + u1.y * u2.y;
    s.a = plus(o, times(normalOf(u1), a.half));
    s.b = minus(o, times(normalOf(u2), b.half));
    double u = 0, v = 0;
    if (std::abs(c) > 1e-9) {
        u = (b.half + a.half * q) / c;
        v = (a.half + b.half * q) / c;
    }
    double sa = .48 * a.length, tb = .48 * b.length;
    if (c < 0 && q > -.8) { // the outer side of a bend: a short curve, so that it does not eat the rib
        sa = std::min(sa, 1.3 * a.half);
        tb = std::min(tb, 1.3 * b.half);
    }
    // Nearly straight on, ribs of two widths: their offset edges meet far away, or never. The curve steps
    // from one width to the other as it does where they are exactly opposite.
    if (q < straightOn && (std::abs(u) >= sa || std::abs(v) >= tb)) {
        u = v = 0;
    }
    const double k = c > 0 && q > 0 ? .82 : .60;
    s.fits = !(u >= sa || v >= tb);
    s.p0 = plus(s.a, times(u1, sa));
    s.p1 = plus(s.a, times(u1, sa - k * (sa - u)));
    s.p2 = plus(s.b, times(u2, tb - k * (tb - v)));
    s.p3 = plus(s.b, times(u2, tb));
    return s;
}
void sampleCurve(const Sector& s, Ring& out) {
    const double around = length(minus(s.p1, s.p0)) + length(minus(s.p2, s.p1)) + length(minus(s.p3, s.p2));
    const int pieces = std::clamp(int(std::ceil(around / .08)), 4, 240);
    for (int i = 0; i <= pieces; ++i) {
        const double t = double(i) / pieces, m = 1 - t;
        const double b0 = m * m * m, b1 = 3 * m * m * t, b2 = 3 * m * t * t, b3 = t * t * t;
        const WorldPoint p{b0 * s.p0.x + b1 * s.p1.x + b2 * s.p2.x + b3 * s.p3.x,
                           b0 * s.p0.y + b1 * s.p1.y + b2 * s.p2.y + b3 * s.p3.y};
        if (out.empty() || length(minus(out.back(), p)) > 1e-7) {
            out.push_back(p);
        }
    }
}
double signedArea(const Ring& ring) {
    double sum = 0;
    for (size_t k = 0; k < ring.size(); ++k) {
        const auto a = ring[k], b = ring[(k + 1) % ring.size()];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum / 2;
}
size_t components(const SupportGraph& graph, const std::vector<bool>& removed) {
    std::vector<size_t> parent(graph.nodes.size());
    std::iota(parent.begin(), parent.end(), size_t{0});
    auto root = [&](size_t i) {
        while (parent[i] != i) {
            i = parent[i] = parent[parent[i]];
        }
        return i;
    };
    std::vector<bool> used(graph.nodes.size(), false);
    for (size_t e = 0; e < graph.edges.size(); ++e) {
        if (!removed[e]) {
            const auto& edge = graph.edges[e];
            used[edge.from] = used[edge.to] = true;
            parent[root(edge.from)] = root(edge.to);
        }
    }
    size_t count = 0;
    for (size_t i = 0; i < graph.nodes.size(); ++i) {
        count += used[i] && root(i) == i;
    }
    return count;
}
} // namespace

SupportGraph bridgeGraph(double spanM, const Cliff& left, const Cliff& right, double ribM) {
    SupportGraph graph;
    const double scale = ribM / .36, mean = (left.heightM + right.heightM) / 2;
    // The main ribs' contacts, the deeper side's further out; the link between them keeps a length.
    double reach[2]{};
    const Cliff* sides[2]{&left, &right};
    for (int s = 0; s < 2; ++s) {
        reach[s] = .37 * spanM * (mean > 0 ? std::pow(sides[s]->heightM / mean, .35) : 1.);
    }
    if (reach[0] + reach[1] > .9 * spanM) {
        const double shrink = .9 * spanM / (reach[0] + reach[1]);
        reach[0] *= shrink;
        reach[1] *= shrink;
    }
    size_t e[2]{};
    for (int s = 0; s < 2; ++s) {
        const Cliff& cliff = *sides[s];
        const double h = cliff.heightM;
        // Local x from this side's cliff towards the middle; the right side is mirrored.
        auto at = [&](double x, double y) { return WorldPoint{s == 0 ? x : spanM - x, y}; };
        const auto w = bridgeWidths(h, spanM, scale);
        const size_t a = add(graph, at(faceAt(cliff, h), h));
        const size_t b = add(graph, at(faceAt(cliff, .55 * h), .55 * h));
        const size_t c = add(graph, at(0, 0));
        const size_t d = add(graph, at(13 * spanM / 96, 0));
        e[s] = add(graph, at(reach[s], 0));
        const size_t f = add(graph, at(15 * spanM / 96, .4 * h));
        const size_t g = add(graph, at(faceAt(cliff, 1.2 * h) - ribM, 1.2 * h));
        graph.contacts.insert(graph.contacts.end(), {c, d, e[s]});
        rib(graph, g, a, w.ga);
        rib(graph, a, b, w.ab);
        rib(graph, b, c, w.bc);
        rib(graph, c, d, w.slab);
        rib(graph, d, e[s], w.slab);
        rib(graph, b, d, w.bd);
        rib(graph, a, f, w.af);
        rib(graph, f, e[s], w.fe);
    }
    rib(graph, e[0], e[1], bridgeWidths(mean, spanM, scale).slab);
    std::ranges::sort(graph.contacts);
    return graph;
}

SupportGraph cantileverGraph(double reachM, const Cliff& anchor, double ribM) {
    SupportGraph graph;
    const double h = anchor.heightM, w = ribM, l = reachM;
    const size_t a = add(graph, {faceAt(anchor, h), h});
    const size_t b = add(graph, {faceAt(anchor, .5 * h), .5 * h});
    const size_t c = add(graph, {0, 0});
    const size_t d = add(graph, {.35 * l, 0});
    const size_t e = add(graph, {.83 * l, 0});
    const size_t t = add(graph, {.92 * l, 0});
    const size_t f = add(graph, {.38 * l, .36 * h});
    const size_t g = add(graph, {faceAt(anchor, 1.2 * h) - w, 1.2 * h});
    graph.contacts = {c, d, e, t};
    rib(graph, g, a, 1.5 * w);
    rib(graph, a, b, 2.1 * w);
    rib(graph, b, c, 1.65 * w);
    rib(graph, c, d, .8 * w);
    rib(graph, d, e, .8 * w);
    rib(graph, e, t, .75 * w);
    rib(graph, b, d, .95 * w);
    rib(graph, a, f, 1.25 * w);
    rib(graph, f, e, 1.12 * w);
    return graph;
}

SupportGraph treeGraph(const ColumnBase& base, std::span<const SupportArea> areas, double ribM) {
    SupportGraph graph;
    if (areas.empty()) {
        return graph;
    }
    std::vector<SupportArea> sorted(areas.begin(), areas.end());
    std::ranges::stable_sort(sorted, {}, [](const SupportArea& a) { return a.left + a.right; });
    const size_t root = add(graph, base.at);
    growTree(graph, root, sorted, ribM, true);
    // The foot along the ground, a little into it.
    const double l = length(base.along);
    WorldPoint along = l > 0 ? times(base.along, 1 / l) : WorldPoint{1, 0};
    WorldPoint down{-along.y, along.x};
    if (down.y < 0) {
        down = times(down, -1);
    }
    for (const double reach : {-base.leftM, base.rightM}) {
        if (std::abs(reach) >= .3) {
            const size_t foot = add(graph, plus(plus(base.at, times(along, reach)), times(down, .6)));
            rib(graph, root, foot, 1.5 * ribM);
        }
    }
    return graph;
}

std::vector<Ring> supportOutline(const SupportGraph& graph) {
    std::vector<bool> removed(graph.edges.size(), false);
    // Ribs leaving a node in one direction are one: the widest stays.
    for (size_t i = 0; i < graph.edges.size(); ++i) {
        for (size_t j = i + 1; j < graph.edges.size(); ++j) {
            const auto &p = graph.edges[i], &q = graph.edges[j];
            for (const size_t node : {p.from, p.to}) {
                if (node != q.from && node != q.to) {
                    continue;
                }
                const auto dp = minus(graph.nodes[p.from == node ? p.to : p.from], graph.nodes[node]);
                const auto dq = minus(graph.nodes[q.from == node ? q.to : q.from], graph.nodes[node]);
                const double lp = length(dp), lq = length(dq);
                if (lp > 0 && lq > 0 && std::abs(dp.x * dq.y - dp.y * dq.x) < 1e-9 * lp * lq &&
                    dp.x * dq.x + dp.y * dq.y > 0) {
                    removed[p.widthM >= q.widthM ? j : i] = true;
                }
            }
        }
    }
    std::vector<std::vector<Out>> outs;
    std::vector<std::vector<Sector>> sectors;
    // Where a sector has no room for its curve, the shorter of its ribs goes if the graph stays whole.
    for (size_t pass = 0; pass <= graph.edges.size(); ++pass) {
        outs = outsOf(graph, removed);
        sectors.assign(graph.nodes.size(), {});
        std::optional<size_t> drop;
        const size_t parts = components(graph, removed);
        for (size_t n = 0; n < graph.nodes.size(); ++n) {
            const auto& list = outs[n];
            for (size_t i = 0; i < list.size(); ++i) {
                const auto& a = list[i];
                const auto& b = list[(i + 1) % list.size()];
                auto s = sectorOf(graph.nodes[n], a, b, list.size() == 1);
                if (!s.fits && !drop) {
                    const size_t shorter = a.length <= b.length ? a.edge : b.edge;
                    auto without = removed;
                    without[shorter] = true;
                    if (components(graph, without) == parts) {
                        drop = shorter;
                    }
                }
                sectors[n].push_back(s);
            }
        }
        if (!drop) {
            break;
        }
        removed[*drop] = true;
    }
    // Walk every sector once: after a sector, along its second rib to the node at the other end, on with
    // the sector that starts from the way back.
    std::vector<std::vector<bool>> walked(graph.nodes.size());
    for (size_t n = 0; n < graph.nodes.size(); ++n) {
        walked[n].assign(outs[n].size(), false);
    }
    struct Loop {
        Ring ring;
        size_t node;
    };
    std::vector<Loop> loops;
    for (size_t n = 0; n < graph.nodes.size(); ++n) {
        for (size_t i = 0; i < outs[n].size(); ++i) {
            if (walked[n][i]) {
                continue;
            }
            Ring ring;
            size_t node = n, index = i;
            while (!walked[node][index]) {
                walked[node][index] = true;
                sampleCurve(sectors[node][index], ring);
                const auto& next = outs[node][(index + 1) % outs[node].size()];
                const auto& back = outs[next.other];
                const auto it = std::ranges::find(back, next.edge, &Out::edge);
                node = next.other;
                index = size_t(it - back.begin());
            }
            if (ring.size() >= 3) {
                loops.push_back({std::move(ring), n});
            }
        }
    }
    // Of each connected part, the loop of the largest area is its outline.
    std::vector<size_t> part(graph.nodes.size());
    std::iota(part.begin(), part.end(), size_t{0});
    auto root = [&](size_t i) {
        while (part[i] != i) {
            i = part[i] = part[part[i]];
        }
        return i;
    };
    for (size_t e = 0; e < graph.edges.size(); ++e) {
        if (!removed[e]) {
            part[root(graph.edges[e].from)] = root(graph.edges[e].to);
        }
    }
    std::vector<geometry::LabelledRing> ordered;
    std::vector<size_t> roots;
    for (const auto& loop : loops) {
        const auto r = root(loop.node);
        if (std::ranges::find(roots, r) == roots.end()) {
            roots.push_back(r);
        }
    }
    for (const auto r : roots) {
        const Loop* outer = nullptr;
        for (const auto& loop : loops) {
            if (root(loop.node) == r &&
                (!outer || std::abs(signedArea(loop.ring)) > std::abs(signedArea(outer->ring)))) {
                outer = &loop;
            }
        }
        ordered.push_back(geometry::labelled(outer->ring, 0));
        for (const auto& loop : loops) {
            if (&loop != outer && root(loop.node) == r && std::abs(signedArea(loop.ring)) > 1e-6) {
                ordered.push_back(geometry::labelled(loop.ring, 0));
            }
        }
    }
    std::vector<Ring> rings;
    for (auto& r : geometry::combine(ordered, {}, geometry::BooleanOp::Union)) {
        rings.push_back(std::move(r.ring));
    }
    return rings;
}
} // namespace prkos::buildings
