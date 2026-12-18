#include "casting.hpp"
#include "platforms.hpp"
#include "prkos/geometry/contours.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

namespace prkos::buildings::detail {
namespace {
using geometry::BooleanOp;
/// A slab is carried where something lies this close under its underside.
constexpr double bearingM = .3;
/// The underside is probed for what carries it this often along the slab.
constexpr double sampleM = .25;
/// Shorter stretches the slab spans alone.
constexpr double shortestBridgeM = 12, shortestCantileverM = 2.5;
/// How deep a support reaches below its slab, as a share of its span (H / L), and how much of the face
/// exposed under the slab it may take.
constexpr double bridgeRise = .15, bridgeExposure = .8, cantileverRise = .48, cantileverExposure = .85;
/// A support needs at least this much face under the slab, metres, and this many rib widths.
constexpr double shallowestAnchorM = 1, shallowestAnchorRibs = 3;
/// Where its anchors find no seat, a support tries them this much shallower on the face, as long as the
/// face is deep enough.
constexpr double shallowerShare = .8;
/// A face turns into ground where it runs further across than down over this height.
constexpr double turnSpanM = 1;
/// A rib is followed to its face in steps this long, at most this far past where the graph put its end;
/// the face is felt this far round where it enters.
constexpr double traceStepM = .05, reachPastM = 1, feelM = .25;
/// A seated rib's end stays this far inside the face, and this far from a space that must stay free; the
/// structure is sounded in steps this long, and what must stay hidden is checked this often.
constexpr double seatGapM = .03, cavityMarginM = .05, materialStepM = .02, checkStepM = .1;
/// A lower rib whose face is too thin to bury its end is aimed up the face in this many steps, at most this
/// share of the way to the upper anchor.
constexpr int slideSteps = 8;
constexpr double slideShare = .8;
/// The face's edge at the slab is placed from the face this far below the slab, at most: below the joint.
constexpr double jointBelowM = 1.5;
/// A seated lower rib is at least this many of its half widths long; a rib along the face narrower than
/// this, half, is left out, and it keeps this much more of the structure round it than a rib's end, for a
/// face that bends between its ends.
constexpr double shortestRibs = 4, thinnestAlongM = .04, alongSlackM = .05;
/// What a blend adds is kept this far, beyond the joint radius, from the face where the ribs enter.
constexpr double nearFaceM = 1;
/// The structure a support is joined to is kept this far round its outline: further than its surface's
/// grid and its blends in depth reach.
constexpr double joinedMarginM = 1;
/// A column's crown opens one window under each stretch this long, at most, with gaps this wide.
constexpr double areaM = 14, areaGapM = 2;
/// A column's ribs meet the slab this far inside its underside.
constexpr double contactInM = .08;
/// A column stands on ground at most this far below its slab.
constexpr double deepestColumnM = 300;
/// A rib steeper than this against the slab (sine of the angle) bends towards the viewer where it meets it.
constexpr double bendingSine = .2588; // 15 degrees
/// The C bend, metres, for a rib at least `bendHeightM` long and a slab `defaultDepthM` deep.
constexpr double bendReachM = 4, bendHeightM = 2.4, bendShiftM = 1.04;
/// A support's middle plane lies this share of its slab's depth back.
constexpr double middleShare = 3.14 / 3.80;
/// The grid a support's depth is solved on, in rib widths.
constexpr double cellsPerRib = 5.5;

/// The drawn line of a slab and its underside, by the distance along the line.
struct Line {
    Ring top;
    std::vector<double> at; ///< Along the line, at each point.
    double thickness{};
    explicit Line(const Ring& points, double d) : top(points), thickness(d) {
        at.push_back(0);
        for (size_t k = 1; k < top.size(); ++k) {
            at.push_back(at.back() + length(minus(top[k], top[k - 1])));
        }
    }
    double total() const {
        return at.back();
    }
    size_t segment(double s) const {
        const auto k = size_t(std::upper_bound(at.begin(), at.end(), s) - at.begin());
        return std::clamp<size_t>(k, 1, top.size() - 1) - 1;
    }
    WorldPoint along(double s) const {
        const auto k = segment(s);
        return unit(minus(top[k + 1], top[k]));
    }
    WorldPoint point(double s) const {
        const auto k = segment(s);
        const double t = std::clamp((s - at[k]) / std::max(at[k + 1] - at[k], 1e-12), 0., 1.);
        return plus(top[k], times(minus(top[k + 1], top[k]), t));
    }
    WorldPoint under(double s) const {
        return plus(point(s), times(downward(along(s)), thickness));
    }
};

// The underside's y at x, along a polyline drawn left to right.
double underY(std::span<const WorldPoint> bottom, double x) {
    if (x <= bottom.front().x) {
        return bottom.front().y;
    }
    for (size_t k = 0; k + 1 < bottom.size(); ++k) {
        const auto a = bottom[k], b = bottom[k + 1];
        if (x <= b.x && b.x > a.x) {
            return a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
        }
    }
    return bottom.back().y;
}
// Where the line through `p` along `dir` meets the polyline, nearest `p`; `p` itself where it does not.
WorldPoint onto(std::span<const WorldPoint> line, WorldPoint p, WorldPoint dir) {
    double best = std::numeric_limits<double>::infinity();
    WorldPoint found = p;
    for (size_t k = 0; k + 1 < line.size(); ++k) {
        const auto a = line[k], e = minus(line[k + 1], a);
        const double den = cross(dir, e);
        if (std::abs(den) < 1e-12) {
            continue;
        }
        const auto w = minus(a, p);
        const double lambda = cross(w, e) / den, mu = cross(w, dir) / den;
        if (mu >= -1e-9 && mu <= 1 + 1e-9 && std::abs(lambda) < std::abs(best)) {
            best = lambda;
            found = plus(p, times(dir, lambda));
        }
    }
    return found;
}

using MassProbe = std::function<Mass(WorldPoint)>;
bool solid(Mass m) {
    return m == Mass::Rock || m == Mass::Structure;
}

/// How the face under an end of a span ends, going down.
enum class FaceEnd {
    Limit,   ///< Deeper than a support reaches.
    Ground,  ///< It turns into ground: the floor of a canyon, a lower roof.
    Edge,    ///< Nothing lies under it: an overhang, the foot of a building.
    Opening, ///< A space that must stay free: an opening in the wall, a room.
};
/// The face under one end of a span: x from the end towards the span, by the depth below the slab.
struct Face {
    std::vector<double> depths, xs;
    std::vector<Mass> kinds; ///< What lies behind the face at each depth.
    FaceEnd end = FaceEnd::Limit;
    double exposed() const {
        return depths.empty() ? 0. : depths.back();
    }
    double at(double y) const {
        if (depths.empty() || y <= depths.front()) {
            return xs.empty() ? 0. : xs.front();
        }
        for (size_t k = 1; k < depths.size(); ++k) {
            if (y <= depths[k]) {
                const double t = (y - depths[k - 1]) / (depths[k] - depths[k - 1]);
                return xs[k - 1] + (xs[k] - xs[k - 1]) * t;
            }
        }
        return xs.back();
    }
    Mass kindAt(double y) const {
        if (kinds.empty()) {
            return Mass::Air;
        }
        const auto k = size_t(std::ranges::lower_bound(depths, y) - depths.begin());
        return kinds[std::min(k, kinds.size() - 1)];
    }
};
// The face under one end of a span, as the buildings are cast, down to 1.25 times the depth wanted.
Face faceUnder(WorldPoint origin, WorldPoint towards, WorldPoint down, double wanted, double span,
               const MassProbe& mass) {
    const double dh = std::clamp(wanted / 40, .1, .5), deepest = 1.25 * wanted;
    const double forward = std::max(2., .5 * span), back = std::max(3., .3 * span), step = .2;
    const auto at = [&](double x, double y) {
        return mass(plus(plus(origin, times(towards, x)), times(down, y)));
    };
    // Between x0 (solid or not) and x1 (the other), where it changes.
    const auto edge = [&](double x0, double x1, double y) {
        const bool at0 = solid(at(x0, y));
        for (int k = 0; k < 7; ++k) {
            const double m = (x0 + x1) / 2;
            (solid(at(m, y)) == at0 ? x0 : x1) = m;
        }
        return (x0 + x1) / 2;
    };
    Face face;
    for (double h = dh; h <= deepest + 1e-9; h += dh) {
        const Mass here = at(0, h);
        double x = 0;
        Mass kind = here, m = here;
        if (solid(here)) {
            double ahead = step;
            while (ahead <= forward && solid(m = at(ahead, h))) {
                kind = m;
                ahead += step;
            }
            if (ahead > forward) { // the ground fills the span here: its bottom
                face.depths.push_back(h);
                face.xs.push_back(forward);
                face.kinds.push_back(here);
                face.end = FaceEnd::Ground;
                break;
            }
            if (m == Mass::Cavity) {
                face.end = FaceEnd::Opening;
                break;
            }
            x = edge(ahead - step, ahead, h);
        } else {
            double behind = -step;
            while (here == Mass::Air && behind >= -back && (m = at(behind, h)) == Mass::Air) {
                behind -= step;
            }
            if (here == Mass::Cavity || m == Mass::Cavity) {
                face.end = FaceEnd::Opening;
                break;
            }
            if (behind < -back) {
                face.end = FaceEnd::Edge;
                break;
            }
            x = edge(behind, behind + step, h);
            kind = m;
        }
        // Where the face runs further across than down, over a metre, it turns into ground.
        size_t k = face.depths.size();
        while (k > 0 && face.depths[k - 1] > h - turnSpanM) {
            --k;
        }
        if (k > 0 && x - face.xs[k - 1] > h - face.depths[k - 1]) {
            face.end = FaceEnd::Ground;
            break;
        }
        face.depths.push_back(h);
        face.xs.push_back(x);
        face.kinds.push_back(kind);
    }
    // A face that runs more across than down is ground the slab lands on, not a cliff or a wall to anchor
    // in: the ribs would lie along it.
    const size_t sides =
        face.depths.size() -
        (face.end == FaceEnd::Ground && !face.xs.empty() && face.xs.back() == forward ? 1 : 0);
    if (sides >= 2) {
        const auto point = [&](size_t k) {
            return plus(times(towards, face.xs[k]), times(down, face.depths[k]));
        };
        const auto run = minus(point(sides - 1), point(0));
        if (std::abs(run.y) < std::abs(run.x)) {
            return {};
        }
    }
    return face;
}

/// Where a rib's centre line enters the rock or a structure.
struct Contact {
    WorldPoint at;
    WorldPoint outward; ///< The face's normal there, into the open.
    Mass kind;
};
WorldPoint outwardAt(WorldPoint p, const MassProbe& mass) {
    constexpr int around = 24;
    WorldPoint sum{};
    for (int k = 0; k < around; ++k) {
        const double a = 2 * std::numbers::pi * k / around;
        const WorldPoint d{std::cos(a), std::sin(a)};
        if (mass(plus(p, times(d, feelM))) == Mass::Air) {
            sum = plus(sum, d);
        }
    }
    return unit(sum);
}
// A rib's centre line followed from `from` towards `to`, and a little past it, its band `half` wide either
// side: where it first enters the rock or a structure, once out of what it starts in. None where the band
// reaches a space that must stay free first, or the line enters nothing.
std::optional<Contact> contactOf(WorldPoint from, WorldPoint to, double half, const MassProbe& mass) {
    const auto dir = unit(minus(to, from)), side = downward(dir);
    const double reach = length(minus(to, from)) + reachPastM;
    bool out = !solid(mass(from));
    for (double s = traceStepM; s <= reach; s += traceStepM) {
        const auto p = plus(from, times(dir, s));
        const Mass m = mass(p);
        if (m == Mass::Cavity || mass(plus(p, times(side, half))) == Mass::Cavity ||
            mass(minus(p, times(side, half))) == Mass::Cavity) {
            return std::nullopt;
        }
        if (!solid(m)) {
            out = true;
            continue;
        }
        if (!out) {
            continue;
        }
        double lo = s - traceStepM, hi = s;
        for (int k = 0; k < 8; ++k) {
            const double mid = (lo + hi) / 2;
            (solid(mass(plus(from, times(dir, mid)))) ? hi : lo) = mid;
        }
        const auto at = plus(from, times(dir, hi));
        return Contact{at, outwardAt(at, mass), m};
    }
    return std::nullopt;
}
// How far the rock or a structure runs from `at` along `inward`, as far as `upTo`.
double roomIn(WorldPoint at, WorldPoint inward, double upTo, const MassProbe& mass) {
    double room = 0;
    while (room < upTo && solid(mass(plus(at, times(inward, room + materialStepM))))) {
        room += materialStepM;
    }
    return room;
}
/// A rib's end seated in a structure.
struct Seat {
    WorldPoint node;
    double room;      ///< How deep the structure is there, as far as a seat needs.
    double alongHalf; ///< The widest a rib along the face may be there, half.
};
// A rib `half` wide either side, entering a structure at `contact`, seated in it: its end in the middle of
// what the structure leaves between a gap under its face and a margin before a space that must stay free,
// as deep as a rib's half width and the gap where it can. A rib along the face is narrowed to fit there;
// the rib itself never: none where the structure leaves it no room at all.
std::optional<Seat> seatIn(const Contact& contact, double half, double alongHalf, const MassProbe& mass) {
    const auto inward = times(contact.outward, -1);
    const double needed = 2 * std::max(half, alongHalf) + seatGapM + cavityMarginM;
    const double room = roomIn(contact.at, inward, needed, mass);
    if (half + seatGapM + cavityMarginM > room) {
        return std::nullopt;
    }
    const double in = (std::min(room, needed) + seatGapM - cavityMarginM) / 2;
    return Seat{plus(contact.at, times(inward, in)), room,
                std::min(alongHalf, (room - seatGapM - cavityMarginM) / 2 - alongSlackM)};
}
// Whether a rib's end `half` wide either side, seated where the structure is `room` deep, stays hidden in
// it on its own, with no rib along the face.
bool buried(double half, double room) {
    return 2 * half + seatGapM + cavityMarginM <= room + 1e-9;
}
// Whether a rib from `a` to `b`, `half` wide either side, lies hidden in the rock or a structure.
bool hidden(WorldPoint a, WorldPoint b, double half, const MassProbe& mass) {
    const auto side = downward(unit(minus(b, a)));
    const int steps = std::max(2, int(std::ceil(length(minus(b, a)) / checkStepM)));
    for (int i = 0; i <= steps; ++i) {
        const auto p = plus(a, times(minus(b, a), double(i) / steps));
        for (const double s : {-1., 1.}) {
            if (!solid(mass(plus(p, times(side, s * (half + seatGapM / 2)))))) {
                return false;
            }
        }
    }
    return true;
}

/// The nodes of one side of a support where it meets its face (cantileverGraph(), bridgeGraph()): the
/// lower and the upper anchor, the edge of the face at the slab, the upper rib's contact, the lower rib's
/// bend and the end.
struct SideNodes {
    size_t a, b, c, d, f, g;
};
constexpr SideNodes cantileverSide{0, 1, 2, 3, 6, 7}, bridgeLeft{0, 1, 2, 3, 5, 6},
    bridgeRight{7, 8, 9, 10, 12, 13};
/// One side of a support, mapped into the level.
struct Side {
    SideNodes n;
    const Face* face;
    double height;     ///< Its lower anchor's depth below the slab, as the graph was made.
    WorldPoint origin; ///< Where the slab leaves the face, on its underside.
    WorldPoint x;      ///< Towards the span.
};
/// Where a seated rib's centre line enters a structure: a joint of the support with it.
struct Joint {
    WorldPoint at;
    WorldPoint outward; ///< The face's normal there, into the open.
    double room{};      ///< How deep the structure is there, as far as a seat needs.
};
size_t edgeBetween(const SupportGraph& graph, size_t u, size_t v) {
    const auto it = std::ranges::find_if(graph.edges, [&](const SupportEdge& e) {
        return (e.from == u && e.to == v) || (e.from == v && e.to == u);
    });
    return size_t(it - graph.edges.begin());
}
// Seats one side of a mapped graph in what its face is, marking the ribs left out in `dropped`.
// @return Where its ribs enter a structure, from the slab down; none where it cannot be seated.
std::optional<std::vector<Joint>> seatSide(SupportGraph& graph, std::vector<bool>& dropped, const Side& side,
                                           std::span<const WorldPoint> bottom, WorldPoint down,
                                           const MassProbe& mass) {
    const auto& n = side.n;
    auto& nodes = graph.nodes;
    const auto half = [&](size_t u, size_t v) { return graph.edges[edgeBetween(graph, u, v)].widthM / 2; };
    std::vector<Joint> entered;
    const size_t ga = edgeBetween(graph, n.g, n.a);
    if (side.face->kindAt(.5 * side.height) == Mass::Rock && side.face->kindAt(side.height) == Mass::Rock) {
        // On rock the ribs stay astride the face; the end G only where its cap stays in the rock.
        const double h = half(n.g, n.a), full = length(minus(nodes[n.g], nodes[n.a]));
        const auto along = unit(minus(nodes[n.g], nodes[n.a]));
        const auto buried = [&](WorldPoint p) {
            for (int k = 0; k < 12; ++k) {
                const double a = 2 * std::numbers::pi * k / 12;
                if (mass(plus(p, times({std::cos(a), std::sin(a)}, h + seatGapM))) != Mass::Rock) {
                    return false;
                }
            }
            return true;
        };
        double l = full;
        while (l >= 2 * h && !buried(plus(nodes[n.a], times(along, l)))) {
            l -= .1 * full;
        }
        if (l < 2 * h) {
            dropped[ga] = true;
        } else {
            nodes[n.g] = plus(nodes[n.a], times(along, l));
        }
        return entered;
    }
    // On a building each rib is followed from the slab until it enters the structure, and seated there;
    // the end G, which only rock buries, is left out.
    dropped[ga] = true;
    if (mass(nodes[n.f]) != Mass::Air) {
        return std::nullopt;
    }
    const double af = half(n.a, n.f), bd = half(n.b, n.d), ab = half(n.a, n.b), bc = half(n.b, n.c);
    struct Seated {
        WorldPoint node, contact, outward;
        bool built = false; ///< In a structure, not astride the rock's face.
        double room = 0, depth = 0, along = 0;
    };
    const auto seat = [&](const Contact& contact, double rib, double along) -> std::optional<Seated> {
        if (contact.kind != Mass::Structure) {
            return Seated{contact.at, contact.at, contact.outward}; // on rock: astride its face
        }
        const auto s = seatIn(contact, rib, along, mass);
        if (!s) {
            return std::nullopt;
        }
        return Seated{s->node,     contact.at, contact.outward,
                      true,        s->room,    dot(minus(contact.at, s->node), contact.outward),
                      s->alongHalf};
    };
    const auto upper = contactOf(nodes[n.d], nodes[n.b], bd, mass);
    const auto b = upper ? seat(*upper, bd, std::max(ab, bc)) : std::nullopt;
    if (!b) {
        return std::nullopt;
    }
    // The lower rib: where the face under it is too thin to bury its end, it is aimed further up the face,
    // towards the upper anchor, until it enters the structure where it can be seated.
    const auto aimed = nodes[n.a];
    std::optional<Seated> a;
    bool alongKept = false;
    for (int k = 0; k <= slideSteps && !a; ++k) {
        const auto lower = contactOf(
            nodes[n.f], plus(aimed, times(minus(b->node, aimed), slideShare * k / slideSteps)), af, mass);
        auto tried = lower ? seat(*lower, af, ab) : std::nullopt;
        if (!tried || length(minus(nodes[n.f], tried->node)) < shortestRibs * af) {
            continue;
        }
        const double h = std::min(tried->built ? tried->along : ab, b->built ? b->along : ab);
        alongKept =
            (tried->built || b->built) && h >= thinnestAlongM && hidden(tried->node, b->node, h, mass);
        if (!tried->built || alongKept || buried(af, tried->room)) {
            a = tried;
        }
    }
    if (!a) {
        return std::nullopt;
    }
    nodes[n.a] = a->node;
    nodes[n.b] = b->node;
    bool builtC = false;
    if (b->built) {
        // The face's edge at the slab: straight up from where the face, below the joint with the slab, lies
        // as deep in the structure as the upper anchor.
        const double below = dot(minus(upper->at, side.origin), down);
        const double h = std::min(.5 * below, jointBelowM);
        if (side.face->kindAt(h) == Mass::Structure) {
            const auto face = plus(plus(side.origin, times(side.x, side.face->at(h))), times(down, h));
            const auto outward = outwardAt(face, mass);
            const auto in = minus(face, times(outward, b->depth));
            // The underside, its ends drawn on, for a face that stands further in than the slab's end.
            Ring under(bottom.begin(), bottom.end());
            if (under.size() >= 2) {
                under.front() = plus(under.front(), times(unit(minus(under[0], under[1])), reachPastM));
                under.back() =
                    plus(under.back(), times(unit(minus(under.back(), under[under.size() - 2])), reachPastM));
            }
            const auto c = onto(under, in, times(down, -1));
            if (mass(in) == Mass::Structure && length(minus(c, in)) > 1e-6) {
                nodes[n.c] = c;
                entered.push_back({minus(face, times(down, h)), outward, b->room});
                builtC = true;
            }
        }
        entered.push_back({upper->at, upper->outward, b->room});
    }
    if (a->built) {
        entered.push_back({a->contact, a->outward, a->room});
    }
    // The ribs along the face close the openings between the ribs that leave it: kept where they lie
    // hidden in it, narrowed to fit, else left out (the face itself closes the openings).
    const auto along = [&](size_t u, size_t v, bool builtU, bool builtV, double fitU, double fitV) {
        const size_t e = edgeBetween(graph, u, v);
        if (!builtU && !builtV) {
            return false;
        }
        double h = graph.edges[e].widthM / 2;
        h = std::min({h, builtU ? fitU : h, builtV ? fitV : h});
        if (h < thinnestAlongM || !hidden(nodes[u], nodes[v], h, mass)) {
            dropped[e] = true;
            return false;
        }
        graph.edges[e].widthM = 2 * h;
        return true;
    };
    const bool keptAB = along(n.a, n.b, a->built, b->built, a->along, b->along);
    const bool keptBC = along(n.b, n.c, b->built, builtC, b->along, b->along);
    // An upper anchor left with no rib along the face ends in a cap of its own, which the structure must
    // bury.
    if (b->built && !keptAB && !keptBC && !buried(bd, b->room)) {
        return std::nullopt;
    }
    return entered;
}
// The graph without the ribs dropped and the nodes no rib reaches any more.
void compact(SupportGraph& graph, const std::vector<bool>& dropped) {
    std::vector<SupportEdge> edges;
    std::vector<bool> used(graph.nodes.size(), false);
    for (size_t e = 0; e < graph.edges.size(); ++e) {
        if (!dropped[e]) {
            edges.push_back(graph.edges[e]);
            used[graph.edges[e].from] = used[graph.edges[e].to] = true;
        }
    }
    std::vector<size_t> index(graph.nodes.size());
    std::vector<WorldPoint> nodes;
    for (size_t i = 0; i < graph.nodes.size(); ++i) {
        index[i] = nodes.size();
        if (used[i]) {
            nodes.push_back(graph.nodes[i]);
        }
    }
    for (auto& e : edges) {
        e.from = index[e.from];
        e.to = index[e.to];
    }
    std::vector<size_t> contacts;
    for (const auto c : graph.contacts) {
        if (used[c]) {
            contacts.push_back(index[c]);
        }
    }
    graph = {std::move(nodes), std::move(edges), std::move(contacts)};
}
// Whether an outline keeps out of every space that must stay free, but where the rock hides it.
bool keepsFree(std::span<const Ring> outline, const SupportSite& site) {
    const auto& rock = site.around->rock;
    for (const auto& ring : outline) {
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            const int steps = std::max(1, int(std::ceil(length(minus(b, a)) / checkStepM)));
            for (int i = 0; i < steps; ++i) {
                const auto p = plus(a, times(minus(b, a), double(i) / steps));
                if (site.mass(p) == Mass::Cavity && !(rock && rock(p))) {
                    return false;
                }
            }
        }
    }
    return true;
}
double segmentDistance(WorldPoint p, WorldPoint a, WorldPoint b) {
    const auto e = minus(b, a);
    const double squared = dot(e, e);
    const double t = squared > 0 ? std::clamp(dot(minus(p, a), e) / squared, 0., 1.) : 0.;
    return length(minus(p, plus(a, times(e, t))));
}
// An outline blended into the structure round it (`local`) where its ribs are seated in it: every joint
// between a rib and the face it enters rounded `joint` metres along both, by what that adds in the open
// near the faces the ribs enter (each side's joints, from the slab down, as a line along its face).
std::vector<Ring> blended(std::vector<Ring> outline, std::span<const std::vector<Joint>> seated, double joint,
                          const Region& local, const SupportSite& site) {
    const bool any = std::ranges::any_of(seated, [](const auto& side) { return !side.empty(); });
    if (!any || joint <= 0 || local.empty() || outline.empty()) {
        return outline;
    }
    const auto support = geometry::combine(labelledAll(outline, 0), {}, BooleanOp::Union);
    const auto joined = geometry::combine(support, local, BooleanOp::Union);
    auto rounded = joined;
    fillet(rounded, [&](std::uint32_t, std::uint32_t, double) { return joint; });
    Region kept;
    for (auto& patch : geometry::combine(rounded, joined, BooleanOp::Difference)) {
        const auto& r = patch.ring;
        size_t longest = 0;
        for (size_t k = 1; k < r.size(); ++k) {
            if (length(minus(r[(k + 1) % r.size()], r[k])) >
                length(minus(r[(longest + 1) % r.size()], r[longest]))) {
                longest = k;
            }
        }
        const auto a = r[longest], b = r[(longest + 1) % r.size()];
        const auto inside = plus(times(plus(a, b), .5), times(downward(unit(minus(b, a))), 1e-4));
        const bool near = std::ranges::any_of(seated, [&](const std::vector<Joint>& face) {
            for (size_t k = 0; k < face.size(); ++k) {
                if (segmentDistance(inside, face[k].at, face[std::min(k + 1, face.size() - 1)].at) <=
                    joint + nearFaceM) {
                    return true;
                }
            }
            return false;
        });
        if (near && site.mass(inside) == Mass::Air) {
            kept.push_back(std::move(patch));
        }
    }
    if (kept.empty()) {
        return outline;
    }
    return plain(geometry::combine(support, kept, BooleanOp::Union));
}

// Bends where the graph's ribs come up steeply to the slab.
std::vector<SlabBend> bendsOf(const SupportGraph& graph, const Line& line, double depth) {
    std::vector<SlabBend> bends;
    for (const auto c : graph.contacts) {
        const auto at = graph.nodes[c];
        // The slab's direction over the contact.
        size_t k = 0;
        while (k + 2 < line.top.size() && line.top[k + 1].x < at.x) {
            ++k;
        }
        const auto along = unit(minus(line.top[k + 1], line.top[k]));
        double scale = 0;
        for (const auto& e : graph.edges) {
            if (e.from != c && e.to != c) {
                continue;
            }
            const auto rib = minus(graph.nodes[e.from == c ? e.to : e.from], at);
            const double l = length(rib);
            if (l > 1e-9 && std::abs(cross(times(rib, 1 / l), along)) > bendingSine) {
                scale = std::max(scale, std::min(1., l / bendHeightM));
            }
        }
        if (scale > 0) {
            bends.push_back({at, along, bendReachM * scale, bendHeightM * scale,
                             bendShiftM * scale * depth / defaultDepthM});
        }
    }
    return bends;
}

/// The k of the smooth union with which a support is blended in depth into what it is joined to, metres:
/// its slab, a wall, a roof.
constexpr double slabBlendM = .30, wallBlendM = .40, roofBlendM = .35;

// Where a support is blended in depth: where its ribs meet the slab and where they are seated in a building
// (a roof where the face looks up), each blend no deeper than the structure there nor than the support may
// swell.
std::vector<SupportJoint> jointsOf(const SupportGraph& graph, std::span<const Joint> seated, double around,
                                   double limit) {
    std::vector<SupportJoint> joints;
    for (const auto c : graph.contacts) {
        joints.push_back({graph.nodes[c], std::min(slabBlendM, limit), around});
    }
    for (const auto& joint : seated) {
        const bool roof = -joint.outward.y > std::abs(joint.outward.x);
        joints.push_back({joint.at, std::min({roof ? roofBlendM : wallBlendM, joint.room, limit}), around});
    }
    return joints;
}
Bounds grown(Bounds box, double by) {
    return {box.left - by, box.right + by, box.top - by, box.bottom + by};
}

// The depth of a support whose outline is made, and its surface: joined to `local`, the structure round it
// (its slab, the buildings it is seated in), and blended into it at its joints.
void finish(Support& support, const SupportSite& site, const Line& line, const Region& local,
            std::span<const Joint> seated) {
    auto& depth = support.depth;
    depth.middleM = site.depthM * middleShare;
    depth.limitM = site.depthM - depth.middleM;
    depth.cellM = site.ribM / cellsPerRib;
    depth.bends = bendsOf(support.graph, line, site.depthM);
    depth.joints = jointsOf(support.graph, seated, site.platform->jointRadiusM + site.ribM, depth.limitM);
    if (!local.empty() && !support.outline.empty()) {
        // As much of it as the surface's grid covers, and the blends reach.
        const auto box = grown(boundsOf(labelledAll(support.outline, 0)), joinedMarginM);
        depth.joined = plain(geometry::combine(local, Region{boxRing(box, 0)}, BooleanOp::Intersection));
    }
    const auto& around = *site.around;
    support.rockRevision = around.rockRevision;
    if (around.draft || support.outline.empty()) {
        return;
    }
    for (const auto& building : around.previous) {
        for (const auto& made : building.supports) {
            if (!made.surface.empty() && made.rockRevision == support.rockRevision && made.depth == depth &&
                made.outline == support.outline) {
                support.surface = made.surface;
                return;
            }
        }
    }
    support.surface = supportSurface(support.outline, depth, around.rock);
}

/// Places the supports of one platform. For each stretch of the slab that nothing carries:
///
/// 1. stretches(): where the slab is carried (something lies under its underside, or its end abuts
///    something) and the stretches between, each with whether its ends are held;
/// 2. a stretch held at both ends is bridged, at one end cantilevered from it, at neither carried by a
///    column from the ground; a bridge that finds no seat falls back on a cantilever from either end, and
///    what finds none is listed as unsupported;
/// 3. for a bridge or a cantilever, endAt() finds the face under each held end, as the buildings are cast,
///    and the depths its lower anchor is tried at;
/// 4. place() maps the layout's graph into the level and seats each side in its face (seatSide()), leaves
///    out what was dropped (compact()), casts the outline (supportOutline()), checks that it keeps out of
///    every space that must stay free (keepsFree()), blends its joints into the structure in the plane
///    (blended()), and gives it its depth, blended into the structure in depth too (finish()).
class Placement {
public:
    Placement(const SupportSite& site, std::vector<Support>& supports, std::vector<Unsupported>& unsupported)
        : site_(site), shape_(*site.shape), platform_(*site.platform),
          line_(shape_.top, platform_.thicknessM), supports_(supports), unsupported_(unsupported) {}

    void run() {
        for (const auto& stretch : stretches()) {
            if (stretch.left && stretch.right) {
                if (stretch.span < shortestBridgeM) {
                    continue;
                }
                const auto l = endAt(stretch, stretch.a, stretch.along, bridgeRise, bridgeExposure);
                const auto r =
                    endAt(stretch, stretch.b, times(stretch.along, -1), bridgeRise, bridgeExposure);
                if (!(l && r && bridge(stretch, *l, *r)) && !(l && cantilever(stretch, true)) &&
                    !(r && cantilever(stretch, false))) {
                    unsupported_.push_back({platform_.id, stretch.middle});
                }
            } else if (stretch.left || stretch.right) {
                if (stretch.span >= shortestCantileverM && !cantilever(stretch, stretch.left)) {
                    unsupported_.push_back({platform_.id, stretch.middle});
                }
            } else if (!column()) {
                unsupported_.push_back({platform_.id, stretch.middle});
            }
        }
    }

private:
    /// A stretch of the slab that nothing carries, on its underside.
    struct Stretch {
        bool left{}, right{}; ///< Whether its ends are held.
        WorldPoint a, b;      ///< Its ends.
        WorldPoint along, down;
        double span{};
        WorldPoint middle;
    };
    /// The face under one end of a stretch, and the depths its lower anchor is tried at.
    struct End {
        Face face;
        std::vector<double> heights;
    };

    // Whether something carries the slab at `s` along its line, or abuts its end at `s` towards `out`.
    bool held(double s) const {
        const auto under = line_.under(s), down = downward(line_.along(s));
        return std::ranges::any_of(std::array{.02, .1, .2, bearingM},
                                   [&](double h) { return site_.carries(plus(under, times(down, h))); });
    }
    bool abuts(double s, WorldPoint out) const {
        const auto end = line_.point(s), down = downward(line_.along(s));
        return std::ranges::any_of(std::array{.1, .5, .9}, [&](double share) {
            return site_.carries(
                plus(plus(end, times(out, endProbeM)), times(down, share * line_.thickness)));
        });
    }
    std::vector<Stretch> stretches() const {
        const double total = line_.total();
        const int count = std::max(2, int(std::ceil(total / sampleM)));
        std::vector<double> at(size_t(count) + 1);
        std::vector<bool> carried(at.size());
        for (size_t i = 0; i < at.size(); ++i) {
            at[i] = total * double(i) / count;
            carried[i] = held(at[i]);
        }
        const auto change = [&](double inside, double outside) { // carried at `inside`, not at `outside`
            for (int k = 0; k < 8; ++k) {
                const double m = (inside + outside) / 2;
                (held(m) ? inside : outside) = m;
            }
            return (inside + outside) / 2;
        };
        const bool startHeld = abuts(0, times(line_.along(0), -1)),
                   endHeld = abuts(total, line_.along(total));
        std::vector<Stretch> found;
        for (size_t i = 0; i < at.size();) {
            if (carried[i]) {
                ++i;
                continue;
            }
            size_t j = i;
            while (j + 1 < at.size() && !carried[j + 1]) {
                ++j;
            }
            const double from = i == 0 ? 0. : change(at[i - 1], at[i]);
            const double to = j + 1 == at.size() ? total : change(at[j + 1], at[j]);
            Stretch stretch;
            stretch.left = i > 0 || startHeld;
            stretch.right = j + 1 < at.size() || endHeld;
            stretch.a = line_.under(from);
            stretch.b = line_.under(to);
            stretch.along = unit(minus(stretch.b, stretch.a));
            stretch.down = downward(stretch.along);
            stretch.span = length(minus(stretch.b, stretch.a));
            stretch.middle = line_.under((from + to) / 2);
            found.push_back(stretch);
            i = j + 1;
        }
        return found;
    }

    // The face under the end of a stretch at `origin`, its span running along `x`, and the depths its lower
    // anchor is tried at: on a building whose wall turns into ground (a lower roof) above the depth the span
    // asks for, that depth, the lower rib finding the ground itself; then no deeper than `exposure` of the
    // face, and shallower.
    std::optional<End> endAt(const Stretch& stretch, WorldPoint origin, WorldPoint x, double rise,
                             double exposure) const {
        const double wanted = rise * stretch.span;
        End end{faceUnder(origin, x, stretch.down, wanted, stretch.span, site_.mass), {}};
        const double onFace = std::min(wanted, exposure * end.face.exposed());
        const double shallowest = std::max(shallowestAnchorM, shallowestAnchorRibs * site_.ribM);
        if (onFace < shallowest) {
            return std::nullopt;
        }
        if (end.face.end == FaceEnd::Ground && end.face.kinds.back() == Mass::Structure && wanted > onFace) {
            end.heights.push_back(wanted);
        }
        for (double h = onFace; h >= shallowest; h *= shallowerShare) {
            end.heights.push_back(h);
        }
        return end;
    }
    static Cliff cliffOf(const End& end, double height) {
        return Cliff{height, [&face = end.face](double y) { return face.at(y); }};
    }

    // A bridge between the faces under both ends, their depths tried pairwise, deepest first.
    bool bridge(const Stretch& stretch, const End& l, const End& r) {
        const size_t tries = std::max(l.heights.size(), r.heights.size());
        for (size_t k = 0; k < tries; ++k) {
            const double hl = l.heights[std::min(k, l.heights.size() - 1)],
                         hr = r.heights[std::min(k, r.heights.size() - 1)];
            const std::array sides{Side{bridgeLeft, &l.face, hl, stretch.a, stretch.along},
                                   Side{bridgeRight, &r.face, hr, stretch.b, times(stretch.along, -1)}};
            if (place(SupportLayout::Bridge,
                      bridgeGraph(stretch.span, cliffOf(l, hl), cliffOf(r, hr), site_.ribM), stretch,
                      stretch.a, stretch.along, sides)) {
                return true;
            }
        }
        return false;
    }

    // A cantilever from the face under one end, its depths tried deepest first.
    bool cantilever(const Stretch& stretch, bool fromLeft) {
        const auto origin = fromLeft ? stretch.a : stretch.b;
        const auto x = fromLeft ? stretch.along : times(stretch.along, -1);
        const auto end = endAt(stretch, origin, x, cantileverRise, cantileverExposure);
        if (!end) {
            return false;
        }
        for (const double h : end->heights) {
            const std::array sides{Side{cantileverSide, &end->face, h, origin, x}};
            if (place(SupportLayout::Cantilever, cantileverGraph(stretch.span, cliffOf(*end, h), site_.ribM),
                      stretch, origin, x, sides)) {
                return true;
            }
        }
        return false;
    }

    // A graph in its frame (x along `x` from `origin`, y down the stretch) mapped into the level, each side
    // seated in its face, cast and given depth; false where a side finds no seat or the support would reach
    // into a space that must stay free.
    bool place(SupportLayout layout, SupportGraph graph, const Stretch& stretch, WorldPoint origin,
               WorldPoint x, std::span<const Side> sides) {
        for (auto& node : graph.nodes) {
            node = plus(plus(origin, times(x, node.x)), times(stretch.down, node.y));
        }
        for (const auto c : graph.contacts) {
            graph.nodes[c] = onto(shape_.bottom, graph.nodes[c], stretch.down);
        }
        std::vector<bool> dropped(graph.edges.size(), false);
        std::vector<std::vector<Joint>> seated;
        for (const auto& side : sides) {
            auto joints = seatSide(graph, dropped, side, shape_.bottom, stretch.down, site_.mass);
            if (!joints) {
                return false;
            }
            seated.push_back(std::move(*joints));
        }
        compact(graph, dropped);
        auto outline = supportOutline(graph);
        if (!keepsFree(outline, site_)) {
            return false;
        }
        const auto local = structureRound(outline);
        outline = blended(std::move(outline), seated, platform_.jointRadiusM, local, site_);
        std::vector<Joint> joints;
        for (const auto& side : seated) {
            joints.insert(joints.end(), side.begin(), side.end());
        }
        add(layout, std::move(graph), std::move(outline), local, joints);
        return true;
    }

    // Held nowhere: a column under the rooms that stand on the slab, or under the whole slab.
    bool column() {
        std::vector<std::pair<double, double>> extents;
        const double slabLeft = shape_.top.front().x, slabRight = shape_.top.back().x;
        for (const auto& cell : site_.standing) {
            extents.emplace_back(std::max(cell.left, slabLeft), std::min(cell.right, slabRight));
        }
        std::ranges::sort(extents);
        std::vector<std::pair<double, double>> merged;
        for (const auto& e : extents) {
            if (!merged.empty() && e.first <= merged.back().second + 1e-6) {
                merged.back().second = std::max(merged.back().second, e.second);
            } else if (e.second > e.first) {
                merged.push_back(e);
            }
        }
        if (merged.empty()) {
            merged.emplace_back(slabLeft, slabRight);
        }
        std::vector<SupportArea> areas;
        for (const auto& [l, r] : merged) {
            const int pieces = std::max(1, int(std::ceil((r - l) / areaM)));
            const double gap = pieces > 1 ? areaGapM : 0., w = (r - l - gap * (pieces - 1)) / pieces;
            for (int k = 0; k < pieces; ++k) {
                const double x0 = l + k * (w + gap), mid = x0 + w / 2;
                areas.push_back({x0, x0 + w, underY(shape_.bottom, mid) - contactInM, slabLeft, slabRight});
            }
        }
        double centre = 0;
        for (const auto& area : areas) {
            centre += (area.left + area.right) / 2 / double(areas.size());
        }
        const double startY = underY(shape_.bottom, centre) + bearingM;
        const auto ground = [&](double x, double y0, double y1) -> std::optional<double> {
            double y = y0;
            while (y <= y1 && !site_.carries({x, y})) {
                y += sampleM;
            }
            if (y > y1) {
                return std::nullopt;
            }
            double above = y - sampleM;
            for (int k = 0; k < 8; ++k) {
                const double m = (above + y) / 2;
                (site_.carries({x, m}) ? y : above) = m;
            }
            return y;
        };
        const auto baseY = ground(centre, startY, startY + deepestColumnM);
        if (!baseY) {
            return false;
        }
        ColumnBase base{{centre, *baseY}, {1, 0}};
        const auto lowLeft = ground(centre - 1, *baseY - 3, *baseY + 3),
                   lowRight = ground(centre + 1, *baseY - 3, *baseY + 3);
        if (lowLeft && lowRight) {
            base.along = unit({2, *lowRight - *lowLeft});
        }
        auto graph = treeGraph(base, areas, site_.ribM);
        for (const auto c : graph.contacts) {
            graph.nodes[c].y = underY(shape_.bottom, graph.nodes[c].x) - contactInM;
        }
        auto outline = supportOutline(graph);
        if (!keepsFree(outline, site_)) {
            return false;
        }
        // A column standing on a building is joined to its roof.
        std::vector<Joint> joints;
        const auto down = downward(base.along);
        if (site_.mass(plus(base.at, times(down, seatGapM))) == Mass::Structure) {
            joints.push_back({base.at, times(down, -1), roomIn(base.at, down, wallBlendM, site_.mass)});
        }
        const auto local = structureRound(outline);
        add(SupportLayout::Column, std::move(graph), std::move(outline), local, joints);
        return true;
    }

    // The structure round an outline: its slab and the buildings near it, as far as a blend may reach.
    Region structureRound(std::span<const Ring> outline) const {
        if (!site_.structure || outline.empty()) {
            return {};
        }
        return site_.structure(grown(boundsOf(labelledAll(outline, 0)), platform_.jointRadiusM + 1));
    }
    void add(SupportLayout layout, SupportGraph graph, std::vector<Ring> outline, const Region& local,
             std::span<const Joint> joints) {
        Support support{platform_.id, layout, std::move(graph), std::move(outline), {}, {}, {}};
        finish(support, site_, line_, local, joints);
        supports_.push_back(std::move(support));
    }

    const SupportSite& site_;
    const PlatformShape& shape_;
    const Platform& platform_;
    const Line line_;
    std::vector<Support>& supports_;
    std::vector<Unsupported>& unsupported_;
};
} // namespace

double supportBackM(double slabDepthM, double ribM) {
    const double middle = slabDepthM * middleShare;
    return middle + supportHalfThickness(ribM, slabDepthM - middle);
}

void placeSupports(const SupportSite& site, std::vector<Support>& supports,
                   std::vector<Unsupported>& unsupported) {
    if (site.shape->top.size() < 2) {
        return;
    }
    Placement(site, supports, unsupported).run();
}
} // namespace prkos::buildings::detail
