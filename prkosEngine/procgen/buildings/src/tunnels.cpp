#include "tunnels.hpp"
#include "casting.hpp"
#include "prkos/geometry/contours.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <tuple>

namespace prkos::buildings {
bool isShaft(WorldPoint a, WorldPoint b) {
    const double length = std::hypot(b.x - a.x, b.y - a.y);
    return length > 0 && std::abs(b.y - a.y) > std::sin(shaftDeg * std::numbers::pi / 180) * length;
}

bool Tunnel::valid() const {
    const auto in = [](double v, double low, double high) {
        return std::isfinite(v) && v >= low && v <= high;
    };
    if (!in(clearWidthM, .5, 12) || !in(wallM, .1, 2) || !in(depthM, .5, 20) || !in(cornerRadiusM, 0, 10) ||
        !in(junctionRadiusM, 0, 5) || (inhabitants && !in(*inhabitants, 0, mostInhabitants))) {
        return false;
    }
    size_t distinct = 0;
    const WorldPoint* last = nullptr;
    for (const auto& p : points) {
        if (!std::isfinite(p.at.x) || !std::isfinite(p.at.y) || (p.widthM && !in(*p.widthM, .5, 12))) {
            return false;
        }
        if (!last || std::hypot(p.at.x - last->x, p.at.y - last->y) > 1e-6) {
            ++distinct;
            last = &p.at;
        }
    }
    return distinct >= 2;
}

namespace detail {
namespace {
/// Points of a tunnel's line closer than this are one point, metres.
constexpr double touchM = 1e-6;
/// A bend's mitre reaches at most this many clear widths (at least metres) from its point; past that the
/// bend is cut off square.
constexpr double mitreWidths = 4;
/// A corner of the outer face reaches at most this many walls from the corner of the space inside it.
constexpr double mitreWalls = 3;
/// The outer face's corners are rounded at least this much, metres.
constexpr double smallestRadiusM = .15;
// With rock: an end opens where rock lies against the tunnel within this of it and at least `exitShare` of
// the space past it is free; it stays blind where no more than `blindShare` is. Rock is looked for this far
// outside the structure.
constexpr double exitReachM = 4, exitShare = .6, blindShare = .25, besideM = .25;

// Whether an edge of a space (space on its right) is a floor: the space lies above it and it is no
// steeper than a shaft.
bool isFloor(WorldPoint a, WorldPoint b) {
    return length(minus(b, a)) > 0 && outward(a, b).y >= std::cos(shaftDeg * std::numbers::pi / 180);
}
bool inBox(const Bounds& b, WorldPoint p) {
    return p.x >= b.left - touchM && p.x <= b.right + touchM && p.y >= b.top - touchM &&
           p.y <= b.bottom + touchM;
}
// The convex hull, solid on the right; empty when the points span no area.
Ring hull(std::vector<WorldPoint> points) {
    std::ranges::sort(points,
                      [](WorldPoint a, WorldPoint b) { return std::tie(a.x, a.y) < std::tie(b.x, b.y); });
    const size_t n = points.size();
    if (n < 3) {
        return {};
    }
    Ring h(2 * n);
    size_t k = 0;
    const auto turnsLeft = [&](WorldPoint p) {
        return cross(minus(h[k - 1], h[k - 2]), minus(p, h[k - 2])) > 1e-12;
    };
    for (size_t i = 0; i < n; ++i) {
        while (k >= 2 && !turnsLeft(points[i])) {
            --k;
        }
        h[k++] = points[i];
    }
    for (size_t i = n - 1, lower = k + 1; i > 0; --i) {
        while (k >= lower && !turnsLeft(points[i - 1])) {
            --k;
        }
        h[k++] = points[i - 1];
    }
    h.resize(k - 1);
    return h.size() >= 3 ? h : Ring{};
}
// The band from `a` to `b` (along one line), from `low` to `high` across it, solid on the right.
LabelledRing bandRing(WorldPoint a, WorldPoint b, WorldPoint across, double low, double high,
                      std::uint32_t label) {
    return geometry::labelled({plus(a, times(across, low)), plus(b, times(across, low)),
                               plus(b, times(across, high)), plus(a, times(across, high))},
                              label);
}
bool mergeable(std::uint32_t a, std::uint32_t b) {
    return (a & outerBit) == (b & outerBit) && tunnelOf(a) == tunnelOf(b);
}
// Drop the points where a ring runs straight on within one tunnel's face: a corner's curve may then run
// along the whole straight. The edge left keeps the label of the part that is not a mouth, else the longer.
void mergeStraight(LabelledRing& r) {
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t i = 0; i < r.ring.size() && r.ring.size() > 3; ++i) {
            const size_t n = r.ring.size(), h = (i + n - 1) % n;
            const auto u = minus(r.ring[i], r.ring[h]), v = minus(r.ring[(i + 1) % n], r.ring[i]);
            const double lu = length(u), lv = length(v);
            const bool straight = std::abs(cross(u, v)) <= 1e-9 * lu * lv && dot(u, v) > 0;
            const auto in = r.labels[h], out = r.labels[i];
            if (!straight || !mergeable(in, out)) {
                continue;
            }
            const bool keepIn = rimOf(out) == Rim::Mouth || (rimOf(in) != Rim::Mouth && lu >= lv);
            r.labels[h] = keepIn ? in : out;
            r.ring.erase(r.ring.begin() + std::ptrdiff_t(i));
            r.labels.erase(r.labels.begin() + std::ptrdiff_t(i));
            if (r.crossings.size() > i) {
                r.crossings.erase(r.crossings.begin() + std::ptrdiff_t(i));
            }
            changed = true;
        }
    }
}
void mergeStraight(Region& region) {
    for (auto& r : region) {
        mergeStraight(r);
    }
}
// The share of the space past a tunnel's end that is free: not rock, or in a room's structure or another
// tunnel, which take its end over. `way` points out of the tunnel, `across` square to it; `low` and `high`
// are the space's extent across it at the end.
double freeBeyond(const std::function<bool(WorldPoint)>& rock, std::span<const Tunnel> tunnels, size_t index,
                  std::span<const Bounds> cells, WorldPoint end, WorldPoint way, WorldPoint across,
                  double low, double high) {
    const auto taken = [&](WorldPoint q) {
        if (std::ranges::any_of(cells, [&](const Bounds& c) { return inBox(c, q); })) {
            return true;
        }
        for (size_t t = 0; t < tunnels.size(); ++t) {
            const auto& other = tunnels[t];
            for (size_t k = 0; t != index && k + 1 < other.points.size(); ++k) {
                const auto a = other.points[k].at, e = minus(other.points[k + 1].at, a);
                const double s = std::clamp(dot(minus(q, a), e) / std::max(dot(e, e), 1e-18), 0., 1.);
                if (length(minus(q, plus(a, times(e, s)))) <=
                    std::max(other.widthAt(k), other.widthAt(k + 1))) {
                    return true;
                }
            }
        }
        return false;
    };
    int free = 0, all = 0;
    for (const double d : {.35, .75, 1.25}) {
        for (const double share : {.15, .38, .62, .85}) {
            const auto q = plus(plus(end, times(way, d)), times(across, low + share * (high - low)));
            free += !rock(q) || taken(q);
            ++all;
        }
    }
    return double(free) / all;
}
// Whether rock lies against a tunnel's structure (from `low` to `high` across it) within exitReachM of its
// end, but not further back than `run`, the length of its last segment.
bool rockBeside(const std::function<bool(WorldPoint)>& rock, WorldPoint end, WorldPoint way,
                WorldPoint across, double low, double high, double run) {
    for (double d = .3; d <= std::min(exitReachM, run); d += .5) {
        const auto at = minus(end, times(way, d));
        if (rock(plus(at, times(across, low - besideM))) || rock(plus(at, times(across, high + besideM)))) {
            return true;
        }
    }
    return false;
}
// Whether an end of a tunnel is open, with the rock: blind where the space past it is mostly rock, open
// where it leaves the rock into free space; otherwise as `byGround` says.
bool opensInRock(const std::function<bool(WorldPoint)>& rock, std::span<const Tunnel> tunnels, size_t index,
                 std::span<const Bounds> cells, WorldPoint end, WorldPoint way, WorldPoint across, double low,
                 double high, double wall, double run, bool byGround) {
    const auto beyond = freeBeyond(rock, tunnels, index, cells, end, way, across, low, high);
    if (beyond <= blindShare) {
        return false;
    }
    return byGround ||
           (beyond >= exitShare && rockBeside(rock, end, way, across, low - wall, high + wall, run));
}
// Whether ground passes between `x0` and `x1` anywhere from `top` to `bottom`.
bool groundNear(std::span<const Ring> walks, double x0, double x1, double top, double bottom) {
    for (const auto& walk : walks) {
        for (size_t k = 0; k + 1 < walk.size(); ++k) {
            const auto a = walk[k], b = walk[k + 1];
            const double lowX = std::max(x0, std::min(a.x, b.x)), highX = std::min(x1, std::max(a.x, b.x));
            if (lowX > highX) {
                continue;
            }
            double y0 = std::min(a.y, b.y), y1 = std::max(a.y, b.y);
            if (std::abs(b.x - a.x) > 1e-12) {
                const double p = a.y + (lowX - a.x) / (b.x - a.x) * (b.y - a.y),
                             q = a.y + (highX - a.x) / (b.x - a.x) * (b.y - a.y);
                y0 = std::min(p, q);
                y1 = std::max(p, q);
            }
            if (y0 <= bottom && y1 >= top) {
                return true;
            }
        }
    }
    return false;
}
// The radius a corner of a tunnel's space is cast with, between edges labelled `in` and `out`: floors
// stay as drawn, with a cove where a wall rises from one; a bend is round by its tunnel's corner radius
// inside and concentric with it outside; a junction by the junction radius.
double spaceRadius(std::span<const Tunnel> tunnels, const Style& style, std::uint32_t in, std::uint32_t out,
                   double turn) {
    const double half = std::abs(turn) / 2;
    const bool floorIn = (in & floorFlag) != 0, floorOut = (out & floorFlag) != 0;
    if (half < 1e-9 || (floorIn && floorOut)) {
        return 0;
    }
    if (floorIn || floorOut) {
        return turn > 0 ? style.coveM / std::tan(half) : 0.;
    }
    if (rimOf(in) == Rim::Mouth || rimOf(out) == Rim::Mouth) {
        return 0;
    }
    const auto& a = tunnels[tunnelOf(in)];
    const auto& b = tunnels[tunnelOf(out)];
    const size_t s = segmentOf(in), t = segmentOf(out);
    if (tunnelOf(in) == tunnelOf(out) && (s > t ? s - t : t - s) <= 1) {
        const auto cap = [](std::uint32_t l) { return rimOf(l) == Rim::Start || rimOf(l) == Rim::End; };
        return turn > 0 && !cap(in) && !cap(out) ? a.cornerRadiusM + a.clearWidthM : a.cornerRadiusM;
    }
    return std::min(a.junctionRadiusM, b.junctionRadiusM);
}
// Cast the rings of a region: each corner a curve running `reach` along its edges (less than the edges
// allow), the edges straight between; each edge of the cast labelled `relabel` of the edge it comes from.
template <class Reach, class Relabel>
Region castRegion(const Region& region, const Reach& reach, const Relabel& relabel) {
    Region cast;
    for (const auto& r : region) {
        const size_t n = r.ring.size();
        if (n < 3) {
            continue;
        }
        std::vector<double> reaches(n), lengths(n);
        for (size_t i = 0; i < n; ++i) {
            lengths[i] = length(minus(r.ring[(i + 1) % n], r.ring[i]));
        }
        for (size_t i = 0; i < n; ++i) {
            const size_t h = (i + n - 1) % n;
            const double turn = turnAt(r.ring[h], r.ring[i], r.ring[(i + 1) % n]);
            reaches[i] = std::max(0., std::min({reach(r.labels[h], r.labels[i], r.ring[i], turn),
                                                edgeShare * lengths[h], edgeShare * lengths[i]}));
        }
        std::vector<size_t> edgeOf, stretches;
        const auto controls = ringControls(
            r.ring, reaches, [](size_t, double) { return 0.; }, [&](size_t e) { return lengths[e]; },
            &edgeOf);
        LabelledRing out{geometry::smoothRing(controls, chordM, &stretches), {}, {}};
        out.labels.reserve(stretches.size());
        for (const auto k : stretches) {
            out.labels.push_back(relabel(r.labels[edgeOf[k]]));
        }
        if (out.ring.size() >= 3) {
            cast.push_back(std::move(out));
        }
    }
    return cast;
}
} // namespace

double groundGap(std::span<const Ring> walks, double x0, double x1, double floor, double overM) {
    double best = std::numeric_limits<double>::infinity();
    for (const auto& walk : walks) {
        for (size_t k = 0; k + 1 < walk.size(); ++k) {
            const auto a = walk[k], b = walk[k + 1];
            const double lowX = std::max(x0, std::min(a.x, b.x)), highX = std::min(x1, std::max(a.x, b.x));
            if (lowX > highX) {
                continue;
            }
            double y0 = std::min(a.y, b.y), y1 = std::max(a.y, b.y);
            if (std::abs(b.x - a.x) > 1e-12) {
                const double p = a.y + (lowX - a.x) / (b.x - a.x) * (b.y - a.y),
                             q = a.y + (highX - a.x) / (b.x - a.x) * (b.y - a.y);
                y0 = std::min(p, q);
                y1 = std::max(p, q);
            }
            // Positive below the floor.
            const double g0 = std::max(y0 - floor, -overM), g1 = std::min(y1 - floor, stepDownM);
            if (g0 <= g1) {
                best = std::min(best, g0 > 0 ? g0 : g1 < 0 ? -g1 : 0.);
            }
        }
    }
    return best;
}

TunnelShape tunnelShape(std::span<const Tunnel> tunnels, size_t index, const Style& style,
                        std::span<const Bounds> cells, std::span<const Ring> walks,
                        const std::function<bool(WorldPoint)>& rock) {
    const auto& tunnel = tunnels[index];
    const double wall = tunnel.wall(style);
    std::vector<WorldPoint> at;
    std::vector<double> width;
    for (size_t k = 0; k < tunnel.points.size(); ++k) {
        const auto p = tunnel.points[k].at;
        if (at.empty() || length(minus(p, at.back())) > touchM) {
            at.push_back(p);
            width.push_back(tunnel.widthAt(k));
        }
    }
    TunnelShape shape;
    if (at.size() < 2) {
        return shape;
    }
    // An end in a room is joined to it: drawn on through the room's wall into its hollow, never open. A
    // floor that ends on the room's floor runs on along it, level, so the two floors meet without a step
    // and the tunnel never reaches under the room's floor; otherwise the end runs on as it points, no
    // lower than the floor.
    const auto cellOf = [&](WorldPoint p) {
        const auto it = std::ranges::find_if(cells, [&](const Bounds& c) { return inBox(c, p); });
        return it == cells.end() ? nullptr : &*it;
    };
    const std::array<const Bounds*, 2> rooms{cellOf(at.front()), cellOf(at.back())};
    const std::array joined{rooms[0] != nullptr, rooms[1] != nullptr};
    for (size_t end = 0; end < 2; ++end) {
        if (!rooms[end]) {
            continue;
        }
        const size_t k = end == 0 ? 0 : at.size() - 1, before = end == 0 ? 1 : at.size() - 2;
        const auto way = unit(minus(at[k], at[before]));
        const double into = 1.5 * style.wallM;
        const double floor = rooms[end]->bottom - style.wallM; // a room's cell holds its floor slab
        const bool onFloor = std::abs(at[k].y - floor) < touchM;
        if (onFloor && tunnel.line == TunnelLine::Floor && way.y > 1e-9 && !isShaft(at[before], at[k])) {
            const WorldPoint on{at[k].x + (way.x >= 0 ? into : -into), at[k].y};
            if (end == 0) {
                at.insert(at.begin(), on);
                width.insert(width.begin(), width.front());
            } else {
                at.push_back(on);
                width.push_back(width.back());
            }
            continue;
        }
        const double reach = way.y > 1e-9 ? std::min(into, (floor - at[k].y) / way.y) : into;
        at[k] = plus(at[k], times(way, std::max(0., reach)));
    }
    const size_t n = at.size();
    // One band per segment: across it from `low` to `high` at each end, in units of `across`.
    struct Band {
        WorldPoint a, b, along, across;
        double low0{}, high0{}, low1{}, high1{};
        bool shaft{};
    };
    std::vector<Band> bands;
    for (size_t s = 0; s + 1 < n; ++s) {
        Band band{at[s], at[s + 1], unit(minus(at[s + 1], at[s])), {}};
        band.across = {-band.along.y, band.along.x};
        band.shaft = isShaft(band.a, band.b);
        const auto offsets = [&](double w) {
            if (band.shaft || tunnel.line == TunnelLine::Centre) {
                return std::pair{-w / 2, w / 2};
            }
            return band.across.y < 0 ? std::pair{0., w} : std::pair{-w, 0.}; // the space above the line
        };
        std::tie(band.low0, band.high0) = offsets(width[s]);
        std::tie(band.low1, band.high1) = offsets(width[s + 1]);
        bands.push_back(band);
    }
    const size_t last = bands.size() - 1;
    Region pieces;
    for (size_t s = 0; s <= last; ++s) {
        const auto& b = bands[s];
        const auto point = [&](WorldPoint p, double offset) { return plus(p, times(b.across, offset)); };
        pieces.push_back(
            {{point(b.a, b.low0), point(b.b, b.low1), point(b.b, b.high1), point(b.a, b.high0)},
             {tunnelLabel(index, s, Rim::Low),
              s == last ? tunnelLabel(index, s, Rim::End) : tunnelLabel(index, s + 1, Rim::Joint),
              tunnelLabel(index, s, Rim::High),
              s == 0 ? tunnelLabel(index, s, Rim::Start) : tunnelLabel(index, s, Rim::Joint)},
             {}});
    }
    // At a bend the outside is closed by the mitre of the two bands' outer sides: on the floor where that
    // is the outside, the point itself, so a floor runs on exactly as drawn.
    for (size_t k = 1; k + 1 < n; ++k) {
        const auto& u = bands[k - 1];
        const auto& v = bands[k];
        const auto p = at[k];
        const double turn = std::atan2(cross(u.along, v.along), dot(u.along, v.along));
        if (std::abs(turn) < 1e-9) {
            continue;
        }
        std::vector<WorldPoint> corners{plus(p, times(u.across, u.low1)), plus(p, times(u.across, u.high1)),
                                        plus(p, times(v.across, v.low0)), plus(p, times(v.across, v.high0))};
        const auto p1 = plus(p, times(u.across, turn > 0 ? u.low1 : u.high1)),
                   p2 = plus(p, times(v.across, turn > 0 ? v.low0 : v.high0));
        const double denominator = cross(u.along, v.along);
        if (std::abs(denominator) > 1e-9) {
            const auto mitre = plus(p1, times(u.along, cross(minus(p2, p1), v.along) / denominator));
            if (length(minus(mitre, p)) <= mitreWidths * std::max(width[k], 1.)) {
                corners.push_back(mitre);
            }
        }
        if (auto joint = hull(std::move(corners)); !joint.empty()) {
            pieces.push_back(geometry::labelled(std::move(joint), tunnelLabel(index, k, Rim::Joint)));
        }
    }
    shape.space = geometry::combine(pieces, {}, geometry::BooleanOp::Union);
    mergeStraight(shape.space);
    // The ends: open where ground meets their floor (or passes the mouth of a shaft), the band drawn on
    // past them for casting and the structure cut off square.
    Region cut;
    std::array open{false, false};
    for (size_t end = 0; end < 2; ++end) {
        if (joined[end]) {
            continue;
        }
        const auto& b = end == 0 ? bands.front() : bands.back();
        const auto p = end == 0 ? b.a : b.b;
        const double low = end == 0 ? b.low0 : b.low1, high = end == 0 ? b.high0 : b.high1;
        if (b.shaft) {
            const double half = (high - low) / 2;
            open[end] = groundNear(walks, p.x - half, p.x + half, p.y - groundReachM, p.y + groundReachM);
        } else {
            const auto e1 = plus(p, times(b.across, low)), e2 = plus(p, times(b.across, high));
            const auto foot = e1.y > e2.y ? e1 : e2;
            const bool right = (end == 0 ? -b.along.x : b.along.x) >= 0;
            open[end] = std::isfinite(groundGap(walks, right ? foot.x : foot.x - groundReachM,
                                                right ? foot.x + groundReachM : foot.x, foot.y, levelM));
        }
        if (rock) {
            open[end] = opensInRock(rock, tunnels, index, cells, p, end == 0 ? times(b.along, -1.) : b.along,
                                    b.across, low, high, wall, length(minus(b.b, b.a)), open[end]);
        }
        if (!open[end]) {
            continue;
        }
        const auto label = tunnelLabel(index, end == 0 ? 0 : last, Rim::Mouth);
        const auto onward = [&](double distance) {
            return end == 0 ? std::pair{minus(p, times(b.along, distance)), p}
                            : std::pair{p, plus(p, times(b.along, distance))};
        };
        const auto [a0, b0] = onward(wall + 1);
        shape.beyond.push_back(bandRing(a0, b0, b.across, low, high, label));
        const auto [a1, b1] = onward(wall + 2);
        cut.push_back(bandRing(a1, b1, b.across, low - wall - 1, high + wall + 1, label | outerBit));
    }
    // Floors: the sides of the bands no steeper than a shaft with the space above them, and a closed end
    // that lies almost level (the bottom of a shaft).
    for (auto& r : shape.space) {
        for (size_t i = 0; i < r.ring.size(); ++i) {
            const auto a = r.ring[i], b = r.ring[(i + 1) % r.ring.size()];
            const auto rim = rimOf(r.labels[i]);
            const bool cap = rim == Rim::Start || rim == Rim::End;
            if (cap ? !open[rim == Rim::Start ? 0 : 1] && length(minus(b, a)) > 0 &&
                          outward(a, b).y >= std::sin(shaftDeg * std::numbers::pi / 180)
                    : isFloor(a, b)) {
                r.labels[i] |= floorFlag;
            }
        }
    }
    // The outer face: every edge of the space moved out by the wall, the convex corners closed by their
    // mitres. Where each corner of it lies is kept, to round it as its corner of the space is rounded.
    Region around = shape.space;
    for (const auto& r : shape.space) {
        const size_t m = r.ring.size();
        for (size_t i = 0; i < m; ++i) {
            const size_t h = (i + m - 1) % m;
            const auto before = r.ring[h], p = r.ring[i], after = r.ring[(i + 1) % m];
            const auto normal = outward(p, after);
            const auto face = (r.labels[i] & ~floorFlag) | outerBit;
            const auto inside = tunnelLabel(index, segmentOf(r.labels[i]), Rim::Offset);
            around.push_back({{plus(p, times(normal, wall)), plus(after, times(normal, wall)), after, p},
                              {face, inside, inside, inside},
                              {}});
            const auto n1 = outward(before, p);
            const double turn = turnAt(before, p, after), denominator = 1 + dot(n1, normal);
            if (denominator <= 1e-6) {
                continue; // a hairpin
            }
            const auto corner = plus(p, times(plus(n1, normal), wall / denominator));
            shape.offsets.push_back(
                {corner, spaceRadius(tunnels, style, r.labels[h], r.labels[i], turn), turn, wall});
            if (turn > 1e-9) {
                const auto p1 = plus(p, times(n1, wall)), p2 = plus(p, times(normal, wall));
                const auto in = (r.labels[h] & ~floorFlag) | outerBit;
                if (length(minus(corner, p)) <= mitreWalls * wall) {
                    around.push_back({{p, p1, corner, p2}, {inside, in, face, inside}, {}});
                } else {
                    around.push_back({{p, p1, p2}, {inside, in, inside}, {}});
                }
            }
        }
    }
    shape.outer = geometry::combine(around, {}, geometry::BooleanOp::Union);
    if (!cut.empty()) {
        shape.outer = geometry::combine(shape.outer, cut, geometry::BooleanOp::Difference);
    }
    mergeStraight(shape.outer);
    shape.box = boundsOf(shape.outer);
    return shape;
}

void castGroup(TunnelGroup& group, std::span<const Tunnel> tunnels, std::span<const TunnelShape> shapes,
               const Style& style) {
    Region spaces, outers, beyond;
    std::vector<const OffsetCorner*> offsets;
    group.depthM = 0;
    for (const auto m : group.members) {
        const auto& shape = shapes[m];
        spaces.insert(spaces.end(), shape.space.begin(), shape.space.end());
        outers.insert(outers.end(), shape.outer.begin(), shape.outer.end());
        beyond.insert(beyond.end(), shape.beyond.begin(), shape.beyond.end());
        for (const auto& o : shape.offsets) {
            offsets.push_back(&o);
        }
        group.depthM = std::max(group.depthM, tunnels[m].depth(style));
    }
    group.space = geometry::combine(spaces, {}, geometry::BooleanOp::Union);
    group.outer = geometry::combine(outers, {}, geometry::BooleanOp::Union);
    mergeStraight(group.space);
    mergeStraight(group.outer);
    auto drawn = geometry::combine(group.space, beyond, geometry::BooleanOp::Union);
    mergeStraight(drawn);
    const auto spaceReach = [&](std::uint32_t in, std::uint32_t out, WorldPoint, double turn) {
        return spaceRadius(tunnels, style, in, out, turn) * std::tan(std::abs(turn) / 2);
    };
    // A corner of the outer face, round its corner of the space: concentric would keep the wall its
    // thickness; it is rounded so that the wall is (1 + Style::cornerThickening) walls thick in the middle
    // of the corner (an arc of radius r lies r (s - 1) inside its corner, s = 1 / cos(turn / 2)).
    const auto outerReach = [&](std::uint32_t in, std::uint32_t out, WorldPoint p, double turn) {
        if (rimOf(in) == Rim::Mouth || rimOf(out) == Rim::Mouth) {
            return style.openingRadiusM;
        }
        const double half = std::abs(turn) / 2;
        const auto match = std::ranges::find_if(offsets, [&](const OffsetCorner* o) {
            return std::abs(o->at.x - p.x) < 1e-6 && std::abs(o->at.y - p.y) < 1e-6;
        });
        if (match == offsets.end()) {
            return std::min(tunnels[tunnelOf(in)].junctionRadiusM, tunnels[tunnelOf(out)].junctionRadiusM) *
                   std::tan(half);
        }
        const auto& o = **match;
        const double t = o.wall, k = style.cornerThickening, s = 1 / std::cos(half);
        double radius = 0;
        if (s - 1 < 1e-9) {
            radius = o.radius + (turn > 0 ? t : -t);
        } else if (turn > 0) {
            radius = std::clamp(o.radius + t * (s - 1 - k) / (s - 1), 0., o.radius + t);
        } else {
            radius = o.radius + t * (1 + k - s) / (s - 1);
        }
        return std::max(radius, smallestRadiusM) * std::tan(half);
    };
    const auto mouth = [](std::uint32_t l) { return rimOf(l) == Rim::Mouth ? mouthBit : 0u; };
    const auto spaceCast = castRegion(drawn, spaceReach, [&](std::uint32_t l) {
        return sectionLabel(true, (l & floorFlag) != 0, tunnelOf(l) + 1) | mouth(l);
    });
    const auto outerCast = castRegion(group.outer, outerReach, [&](std::uint32_t l) {
        return sectionLabel(false, false, tunnelOf(l) + 1) | mouth(l);
    });
    group.structure = geometry::combine(outerCast, spaceCast, geometry::BooleanOp::Difference);
    fillet(group.structure, [&](std::uint32_t in, std::uint32_t out, double turn) {
        return junctionReach(tunnels, style, in, out, turn);
    });
    group.inside = geometry::combine(spaceCast, outerCast, geometry::BooleanOp::Intersection);
    group.face = outerCast;
}

std::vector<Path> tunnelFloors(const Region& space, std::span<const Tunnel> tunnels, const Region& cutters,
                               const std::function<bool(WorldPoint)>& keep) {
    struct Run {
        size_t tunnel;
        Ring points;
    };
    std::vector<Run> runs;
    for (const auto& r : space) {
        const size_t n = r.ring.size();
        const auto floorAt = [&](size_t e) { return (r.labels[e] & floorFlag) != 0; };
        const auto begins = [&](size_t e) {
            const size_t before = (e + n - 1) % n;
            return floorAt(e) && (!floorAt(before) || tunnelOf(r.labels[before]) != tunnelOf(r.labels[e]));
        };
        size_t start = 0;
        while (start < n && !begins(start)) {
            ++start;
        }
        if (start == n) {
            continue;
        }
        for (size_t k = 0; k < n; ++k) {
            const size_t e = (start + k) % n;
            if (!floorAt(e)) {
                continue;
            }
            if (begins(e)) {
                runs.push_back({tunnelOf(r.labels[e]), {r.ring[e]}});
            }
            runs.back().points.push_back(r.ring[(e + 1) % n]);
        }
    }
    struct Piece {
        size_t tunnel;
        Ring points;
    };
    std::vector<Piece> pieces;
    for (auto& run : runs) {
        std::ranges::reverse(run.points); // floors of a space run right to left round it
        for (auto& piece :
             geometry::trimPath(run.points, cutters, [&](WorldPoint m, bool) { return keep(m); })) {
            if (piece.size() >= 2) {
                pieces.push_back({run.tunnel, std::move(piece)});
            }
        }
    }
    std::ranges::stable_sort(pieces, [](const Piece& a, const Piece& b) {
        return std::tie(a.tunnel, a.points.front().x) < std::tie(b.tunnel, b.points.front().x);
    });
    std::vector<Path> floors;
    for (auto& piece : pieces) {
        floors.push_back({tunnels[piece.tunnel].id, std::move(piece.points)});
    }
    return floors;
}

void fillet(Region& rings, const std::function<double(std::uint32_t, std::uint32_t, double)>& reach,
            Region* patches) {
    for (auto& r : rings) {
        const size_t n = r.ring.size();
        if (n < 3 || r.crossings.size() != n) {
            continue;
        }
        std::vector<double> lengths(n);
        double perimeter = 0;
        for (size_t i = 0; i < n; ++i) {
            lengths[i] = length(minus(r.ring[(i + 1) % n], r.ring[i]));
            perimeter += lengths[i];
        }
        struct Round {
            size_t at;
            double turn, reach;
            size_t fromEdge{}, toEdge{}; ///< The edges the curve leaves and meets.
            WorldPoint from{}, to{};
        };
        std::vector<Round> rounds;
        for (size_t i = 0; i < n; ++i) {
            if (!r.crossings[i]) {
                continue;
            }
            const size_t h = (i + n - 1) % n;
            const double turn = turnAt(r.ring[h], r.ring[i], r.ring[(i + 1) % n]);
            const double d = std::abs(turn) < 1e-3 ? 0. : reach(r.labels[h], r.labels[i], turn);
            if (d > 1e-4) {
                rounds.push_back({i, turn, d, 0, 0, {}, {}});
            }
        }
        if (rounds.empty()) {
            continue;
        }
        std::vector<bool> removed(n, false);
        std::vector<int> insertAfter(n, -1);
        for (size_t q = 0; q < rounds.size(); ++q) {
            auto& round = rounds[q];
            // Half way to the next crossing either way, and never onto a floor but the one the crossing
            // itself lies on (`reach` decides whether that one is rounded at all).
            const auto leaves = r.labels[(round.at + n - 1) % n], meets = r.labels[round.at];
            double ahead = 0, behind = 0, limitAhead = perimeter / 4, limitBehind = perimeter / 4;
            for (size_t k = 0, j = round.at; k < n && ahead < limitAhead; ++k, j = (j + 1) % n) {
                if ((r.labels[j] & floorBit) && r.labels[j] != meets) {
                    limitAhead = ahead;
                    break;
                }
                ahead += lengths[j];
                if (r.crossings[(j + 1) % n]) {
                    limitAhead = std::min(limitAhead, ahead / 2);
                }
            }
            for (size_t k = 0, j = round.at; k < n && behind < limitBehind; ++k, j = (j + n - 1) % n) {
                const size_t e = (j + n - 1) % n;
                if ((r.labels[e] & floorBit) && r.labels[e] != leaves) {
                    limitBehind = behind;
                    break;
                }
                behind += lengths[e];
                if (r.crossings[e]) {
                    limitBehind = std::min(limitBehind, behind / 2);
                }
            }
            const double d = std::min({round.reach, limitAhead, limitBehind});
            if (d <= 1e-4) {
                round.reach = 0;
                continue;
            }
            round.reach = d;
            double left = d;
            size_t j = round.at;
            for (;;) {
                const size_t e = (j + n - 1) % n;
                if (lengths[e] >= left) {
                    round.fromEdge = e;
                    round.from = plus(r.ring[j], times(minus(r.ring[e], r.ring[j]), left / lengths[e]));
                    break;
                }
                left -= lengths[e];
                j = e;
            }
            left = d;
            j = round.at;
            for (;;) {
                const size_t next = (j + 1) % n;
                if (lengths[j] >= left) {
                    round.toEdge = j;
                    round.to = plus(r.ring[j], times(minus(r.ring[next], r.ring[j]), left / lengths[j]));
                    break;
                }
                left -= lengths[j];
                j = next;
            }
            for (size_t v = (round.fromEdge + 1) % n;; v = (v + 1) % n) {
                removed[v] = true;
                if (v == round.toEdge) {
                    break;
                }
            }
            insertAfter[round.fromEdge] = int(q);
        }
        LabelledRing out;
        const auto add = [&](WorldPoint p, std::uint32_t label) {
            if (!out.ring.empty() && length(minus(p, out.ring.back())) < 1e-9) {
                out.labels.back() = label;
                return;
            }
            out.ring.push_back(p);
            out.labels.push_back(label);
            out.crossings.push_back(false);
        };
        for (size_t v = 0; v < n; ++v) {
            if (!removed[v]) {
                add(r.ring[v], r.labels[v]);
                out.crossings.back() = r.crossings[v];
            }
            if (insertAfter[v] < 0) {
                continue;
            }
            const auto& round = rounds[size_t(insertAfter[v])];
            // The curve leaves the ring along it and meets it along it: its control point is where those
            // two lines cross. Between two straight sides that is the crossing itself; where a side bends
            // within the curve's reach (a cast face, the corner of a slab's end) it is not, and the curve
            // would meet the ring at an angle.
            auto p = r.ring[round.at];
            if (round.fromEdge != (round.at + n - 1) % n || round.toEdge != round.at) {
                const auto u = minus(r.ring[(round.fromEdge + 1) % n], r.ring[round.fromEdge]),
                           w = minus(r.ring[(round.toEdge + 1) % n], r.ring[round.toEdge]);
                const double den = cross(u, w), most = 2 * round.reach;
                if (std::abs(den) > 1e-9 * length(u) * length(w)) {
                    const auto across = minus(round.to, round.from);
                    const double a = cross(across, w) / den * length(u),
                                 b = -cross(across, u) / den * length(w);
                    if (a > 0 && b > 0 && a <= most && b <= most) {
                        p = plus(round.from, times(u, a / length(u)));
                    }
                }
            }
            // As many pieces as the curve turns by: more than the ring turns at the crossing where a side
            // bends within the curve's reach.
            const double swept = std::max(std::abs(round.turn), std::abs(turnAt(round.from, p, round.to)));
            const int pieces = std::max(2, int(std::ceil(swept / arcStep)));
            const auto in = r.labels[round.fromEdge], outLabel = r.labels[round.toEdge];
            Ring curve{round.from};
            for (int k = 1; k < pieces; ++k) {
                const double t = double(k) / pieces;
                curve.push_back(plus(plus(times(round.from, (1 - t) * (1 - t)), times(p, 2 * (1 - t) * t)),
                                     times(round.to, t * t)));
            }
            curve.push_back(round.to);
            for (size_t k = 0; k < curve.size(); ++k) {
                add(curve[k], 2 * k + 1 < curve.size() ? in : outLabel);
            }
            if (patches && round.turn > 0) {
                // What the curve cuts off: from where it leaves along the ring to where it meets, back
                // along the curve.
                LabelledRing patch;
                patch.ring.push_back(round.from);
                for (size_t u = (round.fromEdge + 1) % n;; u = (u + 1) % n) {
                    patch.ring.push_back(r.ring[u]);
                    if (u == round.toEdge) {
                        break;
                    }
                }
                patch.ring.push_back(round.to);
                for (size_t k = curve.size() - 2; k > 0; --k) {
                    patch.ring.push_back(curve[k]);
                }
                patch.labels.assign(patch.ring.size(), 0);
                patches->push_back(std::move(patch));
            }
        }
        if (out.ring.size() >= 2 && length(minus(out.ring.front(), out.ring.back())) < 1e-9) {
            out.ring.pop_back();
            out.labels.pop_back();
            out.crossings.pop_back();
        }
        if (out.ring.size() >= 3) {
            r = std::move(out);
        }
    }
}

double junctionReach(std::span<const Tunnel> tunnels, const Style& style, std::uint32_t in, std::uint32_t out,
                     double turn) {
    if ((in | out) & floorBit) {
        return 0;
    }
    if ((in | out) & mouthBit) {
        return style.openingRadiusM;
    }
    double radius = std::numeric_limits<double>::infinity();
    for (const auto label : {in, out}) {
        if (sectionTunnel(label) > 0) {
            radius = std::min(radius, tunnels[sectionTunnel(label) - 1].junctionRadiusM);
        }
    }
    if (!std::isfinite(radius)) {
        radius = style.openingRadiusM;
    }
    return radius * std::tan(std::min(std::abs(turn), 3.) / 2);
}

bool overlaps(const Region& a, const Region& b) {
    const auto p = boundsOf(a), q = boundsOf(b);
    if (p.left > q.right || q.left > p.right || p.top > q.bottom || q.top > p.bottom) {
        return false;
    }
    return geometry::area(geometry::combine(a, b, geometry::BooleanOp::Intersection)) > 1e-9;
}

LabelledRing boxRing(const Bounds& box, std::uint32_t label) {
    return geometry::labelled(
        {{box.left, box.top}, {box.right, box.top}, {box.right, box.bottom}, {box.left, box.bottom}}, label);
}

Bounds boundsOf(const Region& rings) {
    Bounds b{std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
             std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
    for (const auto& r : rings) {
        for (const auto p : r.ring) {
            b = {std::min(b.left, p.x), std::max(b.right, p.x), std::min(b.top, p.y),
                 std::max(b.bottom, p.y)};
        }
    }
    return b;
}

std::vector<Ring> plain(const Region& rings) {
    std::vector<Ring> out;
    out.reserve(rings.size());
    for (const auto& r : rings) {
        out.push_back(r.ring);
    }
    return out;
}

Region labelledAll(std::span<const Ring> rings, std::uint32_t label) {
    Region out;
    for (const auto& r : rings) {
        if (r.size() >= 3) {
            out.push_back(geometry::labelled(r, label));
        }
    }
    return out;
}
} // namespace detail
} // namespace prkos::buildings
