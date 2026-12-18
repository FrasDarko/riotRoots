#include "platforms.hpp"
#include "casting.hpp"
#include "prkos/geometry/contours.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

namespace prkos::buildings {
bool Platform::valid() const {
    const auto in = [](double v, double low, double high) {
        return std::isfinite(v) && v >= low && v <= high;
    };
    if (points.size() < 2 || !in(thicknessM, .1, 2) || !in(endRoundingM, 0, 1) || !in(jointRadiusM, 0, 5) ||
        !in(depthM, .5, 20) || !in(ribM, .1, 2)) {
        return false;
    }
    const double steepest = std::tan(platformSlopeDeg * std::numbers::pi / 180) * (1 + 1e-9);
    int sense = 0;
    for (size_t k = 0; k + 1 < points.size(); ++k) {
        const auto a = points[k], b = points[k + 1];
        if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) || !std::isfinite(b.y)) {
            return false;
        }
        const double dx = b.x - a.x, dy = b.y - a.y;
        const int s = dx > 1e-6 ? 1 : dx < -1e-6 ? -1 : 0;
        if (s == 0 || (sense != 0 && s != sense) || std::abs(dy) > steepest * std::abs(dx)) {
            return false;
        }
        sense = s;
    }
    return true;
}

namespace detail {
namespace {
using geometry::BooleanOp;
/// An end of a slab is probed this far beyond it for what it joins.
constexpr double endProbeM = .15;
/// A joined end is drawn on this share of the slab's thickness into what it joins, at most `joinDepthM`.
constexpr double joinShare = .5, joinDepthM = .25;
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

WorldPoint plus(WorldPoint a, WorldPoint b) {
    return {a.x + b.x, a.y + b.y};
}
WorldPoint times(WorldPoint v, double s) {
    return {v.x * s, v.y * s};
}
double length(WorldPoint v) {
    return std::hypot(v.x, v.y);
}
WorldPoint unit(WorldPoint v) {
    const double l = length(v);
    return l > 0 ? WorldPoint{v.x / l, v.y / l} : WorldPoint{1, 0};
}
/// Square to a direction to the right: downwards.
WorldPoint downward(WorldPoint along) {
    return {-along.y, along.x};
}
// The underside of a line drawn left to right: each segment offset `thickness` down, square to it, the
// offsets meeting in mitres.
Ring undersideOf(std::span<const WorldPoint> top, double thickness) {
    const size_t n = top.size();
    Ring bottom;
    for (size_t k = 0; k < n; ++k) {
        if (k == 0 || k + 1 == n) {
            const auto along = k == 0 ? unit(minus(top[1], top[0])) : unit(minus(top[k], top[k - 1]));
            bottom.push_back(plus(top[k], times(downward(along), thickness)));
            continue;
        }
        const auto a = downward(unit(minus(top[k], top[k - 1]))),
                   b = downward(unit(minus(top[k + 1], top[k])));
        const auto m = unit(plus(a, b));
        bottom.push_back(plus(top[k], times(m, thickness / std::max(dot(m, a), .25))));
    }
    return bottom;
}
Ring slabRing(std::span<const WorldPoint> top, std::span<const WorldPoint> bottom) {
    Ring ring(top.begin(), top.end());
    ring.insert(ring.end(), bottom.rbegin(), bottom.rend());
    return ring;
}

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

using Probe = std::function<bool(WorldPoint)>;
// The face under one end of a span: x from the end towards the span, y down from the slab.
std::optional<Cliff> cliffAt(WorldPoint origin, WorldPoint towards, WorldPoint down, double span, double rise,
                             double exposure, double rib, const Probe& carries) {
    const double wanted = rise * span, dh = std::clamp(wanted / 40, .1, .5), deepest = 1.25 * wanted;
    const double forward = std::max(2., .5 * span), back = std::max(3., .3 * span), step = .2;
    const auto solid = [&](double x, double y) {
        return carries(plus(plus(origin, times(towards, x)), times(down, y)));
    };
    // Between x0 (solid or not) and x1 (the other), where it changes.
    const auto edge = [&](double x0, double x1, double y) {
        const bool at0 = solid(x0, y);
        for (int k = 0; k < 7; ++k) {
            const double m = (x0 + x1) / 2;
            (solid(m, y) == at0 ? x0 : x1) = m;
        }
        return (x0 + x1) / 2;
    };
    std::vector<double> depths, faces;
    bool reachedBottom = false;
    for (double h = dh; h <= deepest + 1e-9; h += dh) {
        std::optional<double> face;
        bool bottom = false;
        if (solid(0, h)) {
            double x = step;
            while (x <= forward && solid(x, h)) {
                x += step;
            }
            if (x > forward) {
                face = forward; // the ground fills the span here: its bottom
                bottom = true;
            } else {
                face = edge(x - step, x, h);
            }
        } else {
            double x = -step;
            while (x >= -back && !solid(x, h)) {
                x -= step;
            }
            if (x >= -back) {
                face = edge(x, x + step, h);
            }
        }
        if (!face) {
            break;
        }
        depths.push_back(h);
        faces.push_back(*face);
        if (bottom) {
            reachedBottom = true;
            break;
        }
    }
    // A face that runs more across than down is ground the slab lands on, not a cliff or a wall to anchor
    // in: the ribs would lie along it.
    if (const size_t sides = depths.size() - (reachedBottom ? 1 : 0); sides >= 2) {
        const auto at = [&](size_t k) { return plus(times(towards, faces[k]), times(down, depths[k])); };
        const auto run = minus(at(sides - 1), at(0));
        if (std::abs(run.y) < std::abs(run.x)) {
            return std::nullopt;
        }
    }
    const double exposed = depths.empty() ? 0. : depths.back();
    const double height = std::min(wanted, exposure * exposed);
    if (height < std::max(shallowestAnchorM, shallowestAnchorRibs * rib)) {
        return std::nullopt;
    }
    return Cliff{height, [depths, faces](double y) {
                     if (y <= depths.front()) {
                         return faces.front();
                     }
                     for (size_t k = 1; k < depths.size(); ++k) {
                         if (y <= depths[k]) {
                             const double t = (y - depths[k - 1]) / (depths[k] - depths[k - 1]);
                             return faces[k - 1] + (faces[k] - faces[k - 1]) * t;
                         }
                     }
                     return faces.back();
                 }};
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

// The cast of a slab under `top`: the top exactly, the underside's corners round, a free end's lower corner
// by `endRounding`, a joined end square. Edges 0 to n - 2 are the top, n - 1 the right end, n to 2n - 2 the
// underside and 2n - 1 the left end.
Region castSlab(const Ring& top, double d, double endRounding, bool joinedStart, bool joinedEnd,
                size_t owner) {
    const size_t n = top.size();
    const auto ring = slabRing(top, undersideOf(top, d));
    const size_t m = ring.size();
    std::vector<std::uint32_t> labels(m, sectionLabel(false, false, owner));
    std::fill(labels.begin(), labels.begin() + std::ptrdiff_t(n - 1), sectionLabel(false, true, owner));
    std::vector<double> lengths(m), reach(m, 0.);
    for (size_t i = 0; i < m; ++i) {
        lengths[i] = length(minus(ring[(i + 1) % m], ring[i]));
    }
    for (size_t i = n; i < m; ++i) {
        const double turn = turnAt(ring[i - 1], ring[i], ring[(i + 1) % m]);
        double radius = turn > 0 ? d : 2 * d; // the underside's bends: concentric with the line, or wider
        if (i == n) {
            radius = joinedEnd ? 0. : endRounding;
        } else if (i + 1 == m) {
            radius = joinedStart ? 0. : endRounding;
        }
        reach[i] = std::max(0., std::min({radius * std::tan(std::min(std::abs(turn), 3.) / 2),
                                          edgeShare * lengths[i - 1], edgeShare * lengths[i]}));
    }
    std::vector<size_t> edgeOf, stretches;
    const auto controls = ringControls(
        ring, reach, [](size_t, double) { return 0.; }, [&](size_t e) { return lengths[e]; }, &edgeOf);
    geometry::LabelledRing cast{geometry::smoothRing(controls, chordM, &stretches), {}, {}};
    for (const auto k : stretches) {
        cast.labels.push_back(labels[edgeOf[k]]);
    }
    if (cast.ring.size() < 3) {
        return {};
    }
    return geometry::combine(Region{std::move(cast)}, {}, BooleanOp::Union);
}

/// A joined end of a slab's cast runs on into the cast of what it joins at most this far, in steps this long.
constexpr double castOnM = 4, castStepM = .05;

void finish(Support& support, const SupportSite& site, const Line& line) {
    support.outline = supportOutline(support.graph);
    support.depth.middleM = site.depthM * middleShare;
    support.depth.limitM = site.depthM - support.depth.middleM;
    support.depth.cellM = site.ribM / cellsPerRib;
    support.depth.bends = bendsOf(support.graph, line, site.depthM);
    const auto& around = *site.around;
    support.rockRevision = around.rockRevision;
    if (around.draft || support.outline.empty()) {
        return;
    }
    for (const auto& building : around.previous) {
        for (const auto& made : building.supports) {
            if (!made.surface.empty() && made.rockRevision == support.rockRevision &&
                made.depth == support.depth && made.outline == support.outline) {
                support.surface = made.surface;
                return;
            }
        }
    }
    support.surface = supportSurface(support.outline, support.depth, around.rock);
}
} // namespace

Ring platformLine(const Platform& platform) {
    Ring line;
    for (const auto p : platform.points) {
        if (line.empty() || length(minus(p, line.back())) > 1e-6) {
            line.push_back(p);
        }
    }
    if (line.size() >= 2 && line.front().x > line.back().x) {
        std::ranges::reverse(line);
    }
    return line;
}

Region slabUnder(std::span<const WorldPoint> top, double thickness) {
    if (top.size() < 2) {
        return {};
    }
    const auto bottom = undersideOf(top, thickness);
    return geometry::combine(Region{geometry::labelled(slabRing(top, bottom), 0)}, {}, BooleanOp::Union);
}

PlatformShape platformShape(const Platform& platform, size_t owner,
                            const std::function<bool(WorldPoint)>& reaches) {
    PlatformShape shape;
    auto top = platformLine(platform);
    const size_t n = top.size();
    if (n < 2) {
        return shape;
    }
    const double d = platform.thicknessM;
    const auto first = unit(minus(top[1], top[0])), last = unit(minus(top[n - 1], top[n - 2]));
    const auto joins = [&](WorldPoint end, WorldPoint out, WorldPoint down) {
        return std::ranges::any_of(std::array{.1, .5, .9}, [&](double share) {
            return reaches(plus(plus(end, times(out, endProbeM)), times(down, share * d)));
        });
    };
    shape.joinedStart = joins(top.front(), times(first, -1), downward(first));
    shape.joinedEnd = joins(top.back(), last, downward(last));
    shape.top = top;
    const double into = std::min(joinShare * d, joinDepthM);
    if (shape.joinedStart) {
        top.front() = plus(top.front(), times(first, -into));
    }
    if (shape.joinedEnd) {
        top.back() = plus(top.back(), times(last, into));
    }
    shape.joined = top;
    shape.bottom = undersideOf(top, d);
    shape.slab =
        geometry::combine(Region{geometry::labelled(slabRing(top, shape.bottom), 0)}, {}, BooleanOp::Union);
    shape.box = boundsOf(shape.slab);
    shape.cast = castSlab(top, d, platform.endRoundingM, shape.joinedStart, shape.joinedEnd, owner);
    return shape;
}

Region castInto(const PlatformShape& shape, const Platform& platform, size_t owner, const Region& mass,
                const Region& open) {
    const size_t n = shape.joined.size();
    if (n < 2 || mass.empty() || (!shape.joinedStart && !shape.joinedEnd)) {
        return shape.cast;
    }
    const double d = platform.thicknessM;
    const auto inMass = [&](WorldPoint p) { return geometry::covers(mass, p); };
    const auto isOpen = [&](WorldPoint p) { return geometry::covers(open, p); };
    auto top = shape.joined;
    bool moved = false;
    Region fill;
    for (const bool start : {true, false}) {
        if (!(start ? shape.joinedStart : shape.joinedEnd)) {
            continue;
        }
        const auto along = start ? unit(minus(top[1], top[0])) : unit(minus(top[n - 1], top[n - 2]));
        const auto out = start ? times(along, -1) : along, down = downward(along);
        const auto end = start ? top.front() : top.back();
        // The end's section, from the top square down through the slab.
        const auto section = [&](WorldPoint at, const auto& test) {
            return std::ranges::all_of(std::array{0., .25, .5, .75, 1.},
                                       [&](double s) { return test(plus(at, times(down, s * d))); });
        };
        if (!section(end, inMass)) {
            for (double on = castStepM; on <= castOnM + 1e-9; on += castStepM) {
                const auto at = plus(end, times(out, on));
                if (!section(at, [&](WorldPoint p) { return !isOpen(p); })) {
                    break; // never across a space that stays free
                }
                if (section(at, inMass)) {
                    (start ? top.front() : top.back()) = at;
                    moved = true;
                    break;
                }
            }
        }
        // Under the drawn end, where the structure is rounded away below the slab (a rounded corner the
        // slab leaves from), the notch is filled up to the line square down from the drawn end, never into
        // a space that stays free: the slab joins the structure first and only its joint is rounded, never
        // a corner and a joint one after the other.
        const auto foot = plus(start ? shape.top.front() : shape.top.back(), times(down, d));
        const auto below = [&](double t) { return plus(foot, times(down, t)); };
        if (inMass(below(castStepM))) {
            continue;
        }
        double deep = castStepM, wide = castStepM;
        while (deep <= castOnM && !inMass(below(deep))) {
            deep += castStepM;
        }
        while (wide <= castOnM && !inMass(plus(below(castStepM), times(out, wide)))) {
            wide += castStepM;
        }
        if (deep > castOnM || wide > castOnM) {
            continue;
        }
        const auto into = times(out, wide + castStepM), up = times(down, -castStepM);
        const auto block =
            geometry::combine(Region{geometry::labelled({plus(foot, up), below(deep), plus(below(deep), into),
                                                         plus(plus(foot, up), into)},
                                                        sectionLabel(false, false, owner))},
                              {}, BooleanOp::Union);
        auto kept = open.empty() ? block : geometry::combine(block, open, BooleanOp::Difference);
        fill.insert(fill.end(), kept.begin(), kept.end());
    }
    auto cast = moved ? castSlab(top, d, platform.endRoundingM, shape.joinedStart, shape.joinedEnd, owner)
                      : shape.cast;
    if (!fill.empty()) {
        // The joint between the slab and what fills the notch is rounded as a joint with the structure is.
        double shortest = std::numeric_limits<double>::infinity();
        for (size_t k = 0; k + 1 < shape.top.size(); ++k) {
            shortest = std::min(shortest, length(minus(shape.top[k + 1], shape.top[k])));
        }
        const double joint = std::min(platform.jointRadiusM, shortest / 2);
        cast = geometry::combine(cast, fill, BooleanOp::Union);
        fillet(cast, [&](std::uint32_t in, std::uint32_t out, double) {
            return (in | out) & floorBit ? 0. : joint;
        });
    }
    return cast;
}

void placeSupports(const SupportSite& site, std::vector<Support>& supports,
                   std::vector<Unsupported>& unsupported) {
    const auto& shape = *site.shape;
    if (shape.top.size() < 2) {
        return;
    }
    const Line line(shape.top, site.platform->thicknessM);
    const auto& carries = site.carries;
    const auto held = [&](double s) {
        const auto under = line.under(s), down = downward(line.along(s));
        return std::ranges::any_of(std::array{.02, .1, .2, bearingM},
                                   [&](double h) { return carries(plus(under, times(down, h))); });
    };
    // Where the slab's ends abut something that carries it.
    const auto abuts = [&](double s, WorldPoint out) {
        const auto end = line.point(s), down = downward(line.along(s));
        return std::ranges::any_of(std::array{.1, .5, .9}, [&](double share) {
            return carries(plus(plus(end, times(out, endProbeM)), times(down, share * line.thickness)));
        });
    };
    const double total = line.total();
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
    const bool startHeld = abuts(0, times(line.along(0), -1)), endHeld = abuts(total, line.along(total));
    const auto& platform = *site.platform;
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
        const bool left = i > 0 || startHeld, right = j + 1 < at.size() || endHeld;
        i = j + 1;
        const auto a = line.under(from), b = line.under(to);
        const auto along = unit(minus(b, a)), down = downward(along);
        const double span = length(minus(b, a));
        const auto middle = line.under((from + to) / 2);
        const auto place = [&](SupportLayout layout, SupportGraph graph, WorldPoint origin, WorldPoint x) {
            for (auto& node : graph.nodes) {
                node = plus(plus(origin, times(x, node.x)), times(down, node.y));
            }
            for (const auto c : graph.contacts) {
                graph.nodes[c] = onto(shape.bottom, graph.nodes[c], down);
            }
            Support support{platform.id, layout, std::move(graph), {}, {}, {}, {}};
            finish(support, site, line);
            supports.push_back(std::move(support));
        };
        const auto cantilever = [&](bool fromLeft) {
            const auto origin = fromLeft ? a : b, x = fromLeft ? along : times(along, -1);
            const auto cliff =
                cliffAt(origin, x, down, span, cantileverRise, cantileverExposure, site.ribM, carries);
            if (!cliff) {
                return false;
            }
            place(SupportLayout::Cantilever, cantileverGraph(span, *cliff, site.ribM), origin, x);
            return true;
        };
        if (left && right) {
            if (span < shortestBridgeM) {
                continue;
            }
            const auto l = cliffAt(a, along, down, span, bridgeRise, bridgeExposure, site.ribM, carries);
            const auto r =
                cliffAt(b, times(along, -1), down, span, bridgeRise, bridgeExposure, site.ribM, carries);
            if (l && r) {
                place(SupportLayout::Bridge, bridgeGraph(span, *l, *r, site.ribM), a, along);
            } else if (!(l && cantilever(true)) && !(r && cantilever(false))) {
                unsupported.push_back({platform.id, middle});
            }
            continue;
        }
        if (left || right) {
            if (span >= shortestCantileverM && !cantilever(left)) {
                unsupported.push_back({platform.id, middle});
            }
            continue;
        }
        // Held nowhere: a column under the rooms that stand on it, or under the whole slab.
        std::vector<std::pair<double, double>> extents;
        const double slabLeft = shape.top.front().x, slabRight = shape.top.back().x;
        for (const auto& cell : site.standing) {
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
                areas.push_back({x0, x0 + w, underY(shape.bottom, mid) - contactInM, slabLeft, slabRight});
            }
        }
        double centre = 0;
        for (const auto& area : areas) {
            centre += (area.left + area.right) / 2 / double(areas.size());
        }
        const double startY = underY(shape.bottom, centre) + bearingM;
        const auto ground = [&](double x, double y0, double y1) -> std::optional<double> {
            double y = y0;
            while (y <= y1 && !carries({x, y})) {
                y += sampleM;
            }
            if (y > y1) {
                return std::nullopt;
            }
            double above = y - sampleM;
            for (int k = 0; k < 8; ++k) {
                const double m = (above + y) / 2;
                (carries({x, m}) ? y : above) = m;
            }
            return y;
        };
        const auto baseY = ground(centre, startY, startY + deepestColumnM);
        if (!baseY) {
            unsupported.push_back({platform.id, middle});
            continue;
        }
        ColumnBase base{{centre, *baseY}, {1, 0}};
        const auto lowLeft = ground(centre - 1, *baseY - 3, *baseY + 3),
                   lowRight = ground(centre + 1, *baseY - 3, *baseY + 3);
        if (lowLeft && lowRight) {
            base.along = unit({2, *lowRight - *lowLeft});
        }
        auto graph = treeGraph(base, areas, site.ribM);
        for (const auto c : graph.contacts) {
            graph.nodes[c].y = underY(shape.bottom, graph.nodes[c].x) - contactInM;
        }
        Support support{platform.id, SupportLayout::Column, std::move(graph), {}, {}, {}, {}};
        finish(support, site, line);
        supports.push_back(std::move(support));
    }
}
} // namespace detail
} // namespace prkos::buildings
