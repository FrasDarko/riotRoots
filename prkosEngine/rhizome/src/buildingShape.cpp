#include "prkos/rhizome/buildingShape.hpp"
#include "curve.hpp"
#include "prkos/geometry/polygonBooleans.hpp"
#include "prkos/procgen/buildings/shell.hpp"
#include "windowShape.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <tuple>

namespace prkos::rhizome {
using buildings::Building;
using buildings::OpeningKind;
using buildings::ShellRing;
using buildings::Style;
namespace {
/// The least a rounding or a cove takes: a lane of no width would be no surface.
constexpr double leastM = 4e-3;
/// How much of the way to where another rounding would meet it a rounding takes at most.
constexpr double mostOfBall = .85;
/// A part of a rear wall smaller than this is left out, square metres.
constexpr double leastWallM2 = .02;
/// A corner of a rear wall and a point of the section this near are one: the wall's corners are sharp where
/// the section's are a little rounded.
constexpr double nearM = 6e-3;
/// The jamb at the back of a doorway takes so many thicknesses of its wall either side of the middle, as it
/// is drawn (extrusion.cpp).
constexpr double jambShare = .53;

WorldPoint along(WorldPoint p, WorldPoint d, double s) {
    return {p.x + d.x * s, p.y + d.y * s};
}
Vec2 flat(WorldPoint p) {
    return {p.x, p.y};
}
/// A place of the plane as a plate facing the viewer counts it: down, then right, so that its normal is
/// towards the viewer.
Vec2 onPlate(Vec2 p) {
    return {p.y, p.x};
}
bool holds(const Ring& ring, WorldPoint p) {
    return detail::Curve(ring).holds(flat(p));
}

/// The edges of a section, found by place.
class Outlines {
public:
    explicit Outlines(std::span<const ShellRing> rings) {
        for (const auto& ring : rings) {
            const auto n = ring.ring.size();
            auto& along = along_.emplace_back(1, 0.);
            for (std::size_t k = 0; k < n; ++k) {
                const auto a = flat(ring.ring[k]), b = flat(ring.ring[(k + 1) % n]);
                along.push_back(along.back() + math::length(b - a));
                const auto pieces = std::size_t(math::length(b - a) / cellM) + 1;
                for (std::size_t i = 0; i < pieces; ++i) { // no longer than a cell
                    const Edge edge{a + (b - a) * (double(i) / double(pieces)),
                                    a + (b - a) * (double(i + 1) / double(pieces)),
                                    along[k] + (along[k + 1] - along[k]) * double(i) / double(pieces),
                                    std::uint32_t(along_.size() - 1)};
                    cells_[cellOf((edge.a + edge.b) * .5)].push_back(edge);
                }
            }
        }
    }
    /// @return The radius of the largest ball no larger than `reach` that touches a point of a ring from one
    /// side and nothing else of the section. What lies much nearer along the ring does not count: too little
    /// of the ring to tell a curve from a ripple.
    double ball(std::uint32_t ring, std::size_t k, Vec2 at, Vec2 side, double reach) const {
        for (int pass = 0; pass < 12; ++pass) {
            const auto centre = at + side * reach;
            const auto touched = nearest(centre, reach * (1 - 1e-3), ring, along_[ring][k], .3 * reach);
            if (!touched) {
                break;
            }
            const auto d = *touched - at;
            const double smaller = math::dot(d, d) / (2 * std::max(math::dot(d, side), 1e-9));
            if (!(smaller < reach * (1 - 1e-4))) {
                break;
            }
            reach = smaller;
        }
        return reach;
    }

private:
    static constexpr double cellM = .5;
    struct Edge {
        Vec2 a, b;
        double along;
        std::uint32_t ring;
    };
    static std::pair<int, int> cellOf(Vec2 p) {
        return {int(std::floor(p.x / cellM)), int(std::floor(p.y / cellM))};
    }
    std::optional<Vec2> nearest(Vec2 p, double within, std::uint32_t ring, double from, double apart) const {
        std::optional<Vec2> best;
        const auto low = cellOf(p - Vec2{within + cellM / 2, within + cellM / 2}),
                   high = cellOf(p + Vec2{within + cellM / 2, within + cellM / 2});
        for (int x = low.first; x <= high.first; ++x) {
            for (int y = low.second; y <= high.second; ++y) {
                const auto cell = cells_.find({x, y});
                if (cell == cells_.end()) {
                    continue;
                }
                for (const auto& edge : cell->second) {
                    if (edge.ring == ring) {
                        const double way = std::abs(edge.along - from);
                        if (std::min(way, along_[ring].back() - way) < apart) {
                            continue;
                        }
                    }
                    const auto e = edge.b - edge.a;
                    const double t =
                        std::clamp(math::dot(p - edge.a, e) / std::max(math::dot(e, e), 1e-18), 0., 1.);
                    const auto q = edge.a + e * t;
                    if (math::length(p - q) < within) {
                        within = math::length(p - q);
                        best = q;
                    }
                }
            }
        }
        return best;
    }
    std::vector<std::vector<double>> along_; ///< By ring and point.
    std::map<std::pair<int, int>, std::vector<Edge>> cells_;
};

class Caster {
public:
    Caster(const Building& building, const Style& style, const BuildingShapeOptions& options)
        : building_(building), style_(style), options_(options),
          rings_(buildings::shellRings(building, style)), insides_(insidesOf(building)) {
        meetWalls();
        const Outlines outlines(rings_);
        for (std::uint32_t r = 0; r < rings_.size(); ++r) {
            unfold(r, outlines);
        }
        part(&ShellRing::roundM, -1);
        part(&ShellRing::coveM, 1);
    }

    std::shared_ptr<const Shape> cast() {
        findClasses();
        for (std::uint32_t r = 0; r < rings_.size(); ++r) {
            strips(r);
        }
        for (std::uint32_t r = 0; r < rings_.size(); ++r) {
            joinAlong(r);
        }
        front();
        rears();
        for (const auto& strip : strips_) {
            standing(strip);
        }
        return builder_.finish();
    }

private:
    /// What makes edges of a ring one surface.
    struct Class {
        bool buried{}; ///< The terrain covers it: it is no surface.
        Role role{};
        bool rear{};
        double depthM{};
        Id owner;
        bool outside{};             ///< It runs back from the outside of the section.
        std::int32_t platform = -1; ///< Of which slab it is, into Building::platforms.
        bool operator==(const Class&) const = default;
    };
    struct Strip {
        std::uint32_t ring{}, first{}, count{}; ///< Its edges.
        bool whole{};
        std::uint32_t patch{};
        std::vector<double> splits; ///< Where between rounding and cove a neighbour's section ends.
        const Class* what{};
    };
    /// The insides of the building by how deep they are. Rooms and tunnels as deep as each other have one
    /// wall behind them: where a tunnel opens into a room it goes straight on.
    static std::vector<buildings::Interior> insidesOf(const Building& building) {
        std::vector<buildings::Interior> all;
        for (const auto& inside : building.interior) {
            const auto same = std::ranges::find_if(all, [&](const buildings::Interior& other) {
                return std::abs(other.depthM - inside.depthM) < 1e-9;
            });
            if (same == all.end()) {
                all.push_back(inside);
                continue;
            }
            std::vector<geometry::LabelledRing> a, b;
            for (const auto& ring : same->rings) {
                a.push_back(geometry::labelled(ring, 0));
            }
            for (const auto& ring : inside.rings) {
                b.push_back(geometry::labelled(ring, 0));
            }
            same->rings.clear();
            for (auto& ring : geometry::combine(a, b, geometry::BooleanOp::Union)) {
                same->rings.push_back(std::move(ring.ring));
            }
        }
        return all;
    }
    /// A rear wall may end where the section runs straight on, as at the way out of a room: there the section
    /// gets a point of its own, up to which the two are joined.
    void meetWalls() {
        for (const auto& inside : insides_) {
            for (const auto& outline : inside.rings) {
                for (const auto corner : outline) {
                    meet(corner);
                }
            }
        }
    }
    void meet(WorldPoint corner) {
        const auto at = flat(corner);
        for (auto& ring : rings_) {
            const auto n = ring.ring.size();
            for (std::size_t k = 0; k < n; ++k) {
                const auto next = (k + 1) % n;
                const auto a = flat(ring.ring[k]), way = flat(ring.ring[next]) - a;
                const double whole = math::length(way), s = math::dot(at - a, way) / std::max(whole, 1e-12);
                if (s < nearM || s > whole - nearM || std::abs(math::cross(at - a, way)) > nearM * whole) {
                    continue;
                }
                const double t = s / whole;
                const auto put = [&](auto& values, auto value) {
                    values.insert(values.begin() + std::ptrdiff_t(k + 1), value);
                };
                const auto turned = flat(ring.out[k]) * (1 - t) + flat(ring.out[next]) * t;
                const auto out = turned * (1 / std::max(math::length(turned), 1e-12));
                put(ring.roundM, std::lerp(ring.roundM[k], ring.roundM[next], t));
                put(ring.coveM, std::lerp(ring.coveM[k], ring.coveM[next], t));
                put(ring.out, WorldPoint{out.x, out.y});
                put(ring.ring, along(ring.ring[k], {way.x, way.y}, t));
                put(ring.inner, bool(ring.inner[k]));
                put(ring.rear, bool(ring.rear[k]));
                put(ring.depthM, double(ring.depthM[k]));
                put(ring.platform, std::int32_t(ring.platform[k]));
                return;
            }
        }
    }

    const ShellRing& ring(std::uint32_t r) const {
        return rings_[r];
    }
    double roundAt(std::uint32_t r, std::size_t k) const {
        return ring(r).roundM[k];
    }
    double coveAt(std::uint32_t r, std::size_t k) const {
        return ring(r).coveM[k];
    }
    /// The foot of a rounding must not run over that of another, as it does in a corner tighter than the
    /// rounding or on a wall thinner than two: there it is drawn in until it does not. In the picture two
    /// roundings pass through each other there, over some millimetres.
    void unfold(std::uint32_t r, const Outlines& outlines) {
        auto& ring = rings_[r];
        const auto n = ring.ring.size();
        for (std::size_t k = 0; k < n; ++k) {
            const double depth = std::min(ring.depthM[k], ring.depthM[(k + n - 1) % n]);
            const auto at = flat(ring.ring[k]), out = flat(ring.out[k]);
            const double round = std::min(ring.roundM[k], .45 * depth);
            const auto within = [&](Vec2 side, double reach) {
                return std::max(mostOfBall * outlines.ball(r, k, at, side, reach / mostOfBall), leastM);
            };
            ring.roundM[k] = within(out * -1., round);
            ring.coveM[k] = within(out, ring.coveM[k]);
        }
        const auto drawIn = [&](std::vector<double>& reach, double way) {
            bool again = true;
            for (int pass = 0; pass < 60 && again; ++pass) {
                again = false;
                for (std::size_t k = 0; k < n; ++k) {
                    const auto next = (k + 1) % n;
                    const auto foot = [&](std::size_t v) {
                        return flat(along(ring.ring[v], ring.out[v], way * reach[v]));
                    };
                    const auto edge = flat(ring.ring[next]) - flat(ring.ring[k]);
                    if (math::dot(foot(next) - foot(k), edge) >= .1 * math::dot(edge, edge)) {
                        continue;
                    }
                    for (const auto v : {k, next}) {
                        again |= reach[v] > leastM;
                        reach[v] = std::max(reach[v] * .9, leastM);
                    }
                }
            }
        };
        drawIn(ring.roundM, -1);
        drawIn(ring.coveM, 1);
    }

    /// What is still crossed after that, where a long edge passes a bent one: the feet of both are drawn in.
    void part(std::vector<double> ShellRing::* reach, double way) {
        struct Foot {
            std::uint32_t ring, k;
        };
        constexpr double cellM = .25;
        const auto footOf = [&](Foot f, bool end) {
            const auto& of = ring(f.ring);
            const auto v = (f.k + (end ? 1 : 0)) % of.ring.size();
            const bool none = way > 0 && !of.rear[f.k]; // a slab in the open has no cove
            return flat(along(of.ring[v], of.out[v], none ? 0 : way * (of.*reach)[v]));
        };
        for (int pass = 0; pass < 40; ++pass) {
            std::map<std::pair<int, int>, std::vector<Foot>> cells;
            std::vector<std::vector<bool>> crossed;
            bool any = false;
            for (std::uint32_t r = 0; r < rings_.size(); ++r) {
                const auto n = std::uint32_t(ring(r).ring.size());
                crossed.emplace_back(n);
                for (std::uint32_t k = 0; k < n; ++k) {
                    if (way > 0 && !ring(r).rear[k] && ring(r).platform[k] < 0) {
                        continue;
                    }
                    const Foot foot{r, k};
                    const auto a = footOf(foot, false), b = footOf(foot, true);
                    const auto cell = [&](double v) { return int(std::floor(v / cellM)); };
                    for (int x = cell(std::min(a.x, b.x)); x <= cell(std::max(a.x, b.x)); ++x) {
                        for (int y = cell(std::min(a.y, b.y)); y <= cell(std::max(a.y, b.y)); ++y) {
                            auto& others = cells[{x, y}];
                            for (const auto& other : others) {
                                const auto m = std::uint32_t(ring(other.ring).ring.size());
                                if (other.ring == r && ((other.k + 1) % m == k || (k + 1) % n == other.k)) {
                                    continue;
                                }
                                const auto c = footOf(other, false), d = footOf(other, true);
                                const auto side = [](Vec2 p, Vec2 q, Vec2 s) {
                                    return math::cross(q - p, s - p);
                                };
                                if (side(a, b, c) * side(a, b, d) >= 0 ||
                                    side(c, d, a) * side(c, d, b) >= 0) {
                                    continue;
                                }
                                any = true;
                                crossed[r][k] = crossed[other.ring][other.k] = true;
                                // Close together on one ring: a loop, with all that lies on it.
                                const auto apart = other.ring == r ? (k + n - other.k) % n : n;
                                const auto first = apart <= n / 2 ? other.k : k,
                                           count = std::min(apart, n - apart);
                                for (std::uint32_t i = 0; other.ring == r && count < 32 && i < count; ++i) {
                                    crossed[r][(first + i) % n] = true;
                                }
                            }
                            others.push_back(foot);
                        }
                    }
                }
            }
            if (!any) {
                break;
            }
            for (std::uint32_t r = 0; r < rings_.size(); ++r) {
                auto& of = rings_[r].*reach;
                const auto n = of.size();
                for (std::size_t v = 0; v < n; ++v) {
                    if (crossed[r][v] || crossed[r][(v + n - 1) % n]) {
                        of[v] = std::max(of[v] * .9, leastM);
                    }
                }
            }
        }
    }

    Id ownerOf(WorldPoint at, bool inner) const {
        if (inner) {
            for (const auto& hollow : building_.hollows) {
                if (!hollow.rooms.empty() && holds(hollow.box, at)) {
                    return hollow.rooms.front();
                }
            }
        }
        double nearest = 1e30;
        const Id* best = nullptr;
        const auto offer = [&](WorldPoint a, WorldPoint b, const Id& id) {
            const auto e = flat(b) - flat(a);
            const double t =
                std::clamp(math::dot(flat(at) - flat(a), e) / std::max(math::dot(e, e), 1e-12), 0., 1.);
            const double d = math::length(flat(at) - (flat(a) + e * t));
            if (d < nearest - 1e-9) {
                nearest = d;
                best = &id;
            }
        };
        if (inner) {
            for (const auto& floor : building_.floors) {
                if (std::ranges::find(building_.platforms, floor.id) != building_.platforms.end()) {
                    continue; // a slab has its own faces and no others
                }
                for (std::size_t k = 0; k + 1 < floor.points.size(); ++k) {
                    offer(floor.points[k], floor.points[k + 1], floor.id);
                }
            }
        } else {
            for (const auto& side : building_.sides) {
                offer(side.a, side.b, side.room);
            }
        }
        if (best != nullptr) {
            return *best;
        }
        for (const auto* ids : {&building_.rooms, &building_.tunnels, &building_.platforms}) {
            if (!ids->empty()) {
                return ids->front();
            }
        }
        return {};
    }

    void findClasses() {
        for (const auto& ring : rings_) {
            auto& classes = classes_.emplace_back();
            const auto n = ring.ring.size();
            for (std::size_t k = 0; k < n; ++k) {
                const auto a = ring.ring[k], b = ring.ring[(k + 1) % n];
                const auto out = detail::leftOf(detail::unit(flat(b) - flat(a)));
                const WorldPoint middle{(a.x + b.x) / 2, (a.y + b.y) / 2};
                Class what;
                what.rear = ring.rear[k];
                what.depthM = ring.depthM[k];
                what.outside = !ring.inner[k];
                what.platform = ring.platform[k];
                what.role = out.y < -std::numbers::sqrt2 / 2  ? Role::Floor
                            : out.y > std::numbers::sqrt2 / 2 ? Role::Ceiling
                                                              : Role::Wall;
                if (what.platform >= 0) {
                    what.owner = building_.platforms[std::size_t(what.platform)];
                } else if (what.outside) {
                    what.role = Role::Outside;
                    what.owner = ownerOf(middle, false);
                } else {
                    what.owner = ownerOf(along(middle, {out.x, out.y}, .1), true);
                }
                what.buried =
                    what.outside && options_.rock && options_.rock(along(middle, {out.x, out.y}, .05));
                classes.push_back(std::move(what));
            }
        }
    }

    /// The lines round a strip at one of its stations, from the front back: the rounding, places where a
    /// neighbour ends, the cove.
    void strips(std::uint32_t r) {
        const auto& classes = classes_[r];
        const auto n = std::uint32_t(classes.size());
        std::uint32_t start = 0;
        while (start < n && classes[start] == classes[(start + n - 1) % n]) {
            ++start;
        }
        const bool whole = start == n;
        std::vector<Strip> found;
        if (whole) {
            found.push_back({r, 0, n, true, 0, {}, &classes[0]});
        } else {
            for (std::uint32_t k = 0; k < n; ++k) {
                const auto at = (start + k) % n;
                if (found.empty() || !(*found.back().what == classes[at])) {
                    found.push_back({r, at, 0, false, 0, {}, &classes[at]});
                }
                ++found.back().count;
            }
        }
        std::erase_if(found, [](const Strip& s) { return s.what->buried; });
        // Where a strip beside one ends sooner, a lane ends too: then their edges are the same.
        for (auto& strip : found) {
            for (const auto& other : found) {
                for (const bool after : {false, true}) {
                    const auto k = after ? (strip.first + strip.count) % n : strip.first;
                    if (strip.whole || (after ? other.first : (other.first + other.count) % n) != k ||
                        other.what->depthM > strip.what->depthM - 1e-6) {
                        continue;
                    }
                    const double from = roundAt(r, k), to = strip.what->depthM - coveAt(r, k);
                    for (const double z : {other.what->depthM - coveAt(r, k), other.what->depthM}) {
                        const double share = (z - from) / (to - from);
                        if (share > 1e-3 && share < 1 - 1e-3) {
                            strip.splits.push_back(share);
                        }
                    }
                }
            }
            std::ranges::sort(strip.splits);
            const auto same =
                std::ranges::unique(strip.splits, [](double a, double b) { return b - a < 1e-4; });
            strip.splits.erase(same.begin(), same.end());
        }
        for (auto& strip : found) {
            cast(strip);
            strips_.push_back(std::move(strip));
        }
    }
    void cast(Strip& strip) {
        const auto& from = ring(strip.ring);
        const auto n = std::uint32_t(from.ring.size());
        SweepPlan plan;
        plan.ring = strip.whole;
        for (std::uint32_t k = 0; k < strip.count + (strip.whole ? 0u : 1u); ++k) {
            const auto v = (strip.first + k) % n;
            const double round = roundAt(strip.ring, v), cove = coveAt(strip.ring, v);
            plan.stations.push_back({Point3::of({from.ring[v].x, from.ring[v].y, 0}),
                                     Point3::of({from.out[v].x, from.out[v].y, 0}),
                                     {0, 0, 1},
                                     {float(round), float(strip.what->depthM - round - cove), float(cove)},
                                     0});
        }
        // From the front over its rounded edge and back, then through the cove; as it is drawn.
        for (int s = buildings::shellRoundSteps; s >= 0; --s) {
            const double angle = std::numbers::pi / 2 * s / buildings::shellRoundSteps;
            const double ca = std::pow(std::max(0., std::cos(angle)), 2 / buildings::shellRoundPower),
                         sb = std::pow(std::sin(angle), 2 / buildings::shellRoundPower);
            plan.knots.push_back({{float(ca - 1), 0, 0}, {float(1 - sb), 0, 0}, {}, {}});
        }
        for (const double share : strip.splits) {
            plan.knots.push_back({{}, {1, float(share), 0}, {}, {}});
        }
        plan.knots.push_back({{}, {1, 1, 0}, {}, {}});
        if (strip.what->rear) {
            for (int s = 1; s <= buildings::shellCoveSteps; ++s) {
                const double angle = std::numbers::pi / 2 * s / buildings::shellCoveSteps;
                plan.knots.push_back(
                    {{0, 0, float(1 - std::cos(angle))}, {1, 1, float(std::sin(angle))}, {}, {}});
            }
        } else {
            plan.knots.push_back({{}, {1, 1, 1}, {}, {}});
        }
        plan.first = plan.last = plan.high = Closed::Unmodelled;
        strip.patch = builder_.sweep(plan, labelOf(*strip.what, strip.ring));
    }
    Label labelOf(const Class& what, std::uint32_t part) {
        return {what.role, what.owner, part, numbers_[{what.owner, what.role, part}]++};
    }

    /// Strips that follow each other along a ring: the lanes that end at the same places are joined.
    void joinAlong(std::uint32_t r) {
        const auto n = std::uint32_t(ring(r).ring.size());
        for (const auto& a : strips_) {
            if (a.ring != r || a.whole) {
                continue;
            }
            const auto end = (a.first + a.count) % n;
            const auto b = std::ranges::find_if(
                strips_, [&](const Strip& s) { return s.ring == r && !s.whole && s.first == end; });
            const auto& sweep = builder_.sweepOf(a.patch);
            if (b == strips_.end()) {
                for (std::uint32_t j = 0; j < sweep.lanes(); ++j) {
                    builder_.close(a.patch, ShapeBuilder::edgeAtLast(sweep, j), Closed::Rock);
                }
                continue;
            }
            const auto& other = builder_.sweepOf(b->patch);
            for (std::uint32_t j = 0; j < sweep.lanes(); ++j) {
                const auto edge = ShapeBuilder::edgeAtLast(sweep, j);
                const auto one = builder_.ends(a.patch, edge);
                for (std::uint32_t i = 0; i < other.lanes(); ++i) {
                    const auto across = ShapeBuilder::edgeAtFirst(other, i);
                    const auto two = builder_.ends(b->patch, across);
                    if (math::length(one[0] - two[1]) < 1e-4 && math::length(one[1] - two[0]) < 1e-4) {
                        builder_.join(a.patch, edge, b->patch, across);
                        break;
                    }
                }
            }
            if (a.count == n) {
                continue;
            }
        }
        for (const auto& b : strips_) { // begun where the terrain ends
            const bool follows =
                b.whole || std::ranges::any_of(strips_, [&](const Strip& s) {
                    return s.ring == b.ring && !s.whole && (s.first + s.count) % n == b.first;
                });
            if (b.ring == r && !follows) {
                const auto& sweep = builder_.sweepOf(b.patch);
                for (std::uint32_t j = 0; j < sweep.lanes(); ++j) {
                    builder_.close(b.patch, ShapeBuilder::edgeAtFirst(sweep, j), Closed::Rock);
                }
            }
        }
    }

    void front() {
        std::vector<std::vector<Vec2>> outlines;
        std::vector<std::uint32_t> starts;
        std::uint32_t total = 0;
        for (std::uint32_t r = 0; r < rings_.size(); ++r) {
            const auto& from = ring(r);
            const auto n = from.ring.size();
            auto& outline = outlines.emplace_back();
            for (std::size_t k = n; k-- > 0;) { // the solid on its left
                outline.push_back(onPlate(flat(along(from.ring[k], from.out[k], -roundAt(r, k)))));
            }
            starts.push_back(total);
            total += std::uint32_t(n);
        }
        if (outlines.empty()) {
            return;
        }
        const Class what{false, Role::Front, false, 0, ownerOf(rings_[0].ring[0], false)};
        front_ = builder_.plane({{0, 0, 0}, {0, 1, 0}, {1, 0, 0}}, outlines, labelOf(what, 0), Closed::Rock);
        for (const auto& strip : strips_) {
            const auto n = std::uint32_t(ring(strip.ring).ring.size());
            const auto& sweep = builder_.sweepOf(strip.patch);
            for (std::uint32_t k = 0; k < strip.count; ++k) {
                const auto edge = (strip.first + k) % n;
                builder_.join(front_, starts[strip.ring] + (2 * n - 2 - edge) % n, strip.patch,
                              ShapeBuilder::edgeAtLow(sweep, k));
            }
        }
        // Windows in roofs lie in it as in the lid behind it; what of them it shows is their front edge.
        for (const auto& window : building_.windows) {
            for (const auto& frame : window.frames) {
                if (!window.roof) {
                    continue;
                }
                std::vector<Vec2> hole;
                for (const auto p : frame.mouth) {
                    hole.push_back(onPlate(flat(p)));
                }
                builder_.cut(front_, hole, Closed::Unmodelled);
                for (const auto& pane : frame.panes) {
                    std::vector<Vec2> glass;
                    for (const auto p : pane.ring) {
                        glass.push_back(flat(p));
                    }
                    builder_.pane(glass, 0); // the eye looks through it there, whatever roof it lies on
                }
            }
        }
    }

    /// @return The outlines of a rear wall without the feet of the slabs that run back to it: there is no
    /// wall to grow on inside a slab, and round its foot the wall passes into its faces.
    std::vector<Ring> bare(const buildings::Interior& inside) const {
        std::vector<geometry::LabelledRing> wall, solid;
        for (const auto& ring : inside.rings) {
            wall.push_back(geometry::labelled(ring, 0));
        }
        bool any = false;
        for (const auto& ring : rings_) {
            const auto n = ring.ring.size();
            for (std::size_t k = 0; k < n; ++k) {
                if (ring.platform[k] < 0) {
                    continue;
                }
                const auto a = ring.ring[k], b = ring.ring[(k + 1) % n];
                if (!geometry::covers(wall, {(a.x + b.x) / 2, (a.y + b.y) / 2})) {
                    continue;
                }
                if (ring.depthM[k] < inside.depthM - 1e-9) {
                    return inside.rings; // it ends before the wall, which goes on behind it
                }
                any = true;
            }
            solid.push_back(geometry::labelled(ring.ring, 0));
        }
        if (!any) {
            return inside.rings;
        }
        std::vector<Ring> left;
        for (auto& ring : geometry::combine(wall, solid, geometry::BooleanOp::Difference)) {
            left.push_back(std::move(ring.ring));
        }
        return left;
    }

    void rears() {
        // The section's points by place.
        using At = std::pair<std::uint32_t, std::uint32_t>; // ring and point
        std::map<std::pair<int, int>, std::vector<At>> cells;
        const auto cellOf = [](Vec2 p) {
            return std::pair{int(std::floor(p.x / nearM)), int(std::floor(p.y / nearM))};
        };
        const auto placeOf = [&](At v) { return flat(rings_[v.first].ring[v.second]); };
        const auto beside = [&](At v, int by) {
            const auto n = std::uint32_t(rings_[v.first].ring.size());
            return At{v.first, (v.second + n + std::uint32_t(by + int(n)) % n) % n};
        };
        for (std::uint32_t r = 0; r < rings_.size(); ++r) {
            for (std::uint32_t k = 0; k < ring(r).ring.size(); ++k) {
                cells[cellOf(placeOf({r, k}))].emplace_back(r, k);
            }
        }
        // Which edge of a strip it is.
        std::vector<std::vector<std::pair<const Strip*, std::uint32_t>>> stripAt(rings_.size());
        for (std::uint32_t r = 0; r < rings_.size(); ++r) {
            stripAt[r].resize(ring(r).ring.size());
        }
        for (const auto& strip : strips_) {
            for (std::uint32_t k = 0; k < strip.count; ++k) {
                stripAt[strip.ring][(strip.first + k) % ring(strip.ring).ring.size()] = {&strip, k};
            }
        }
        std::set<At> taken; // where a tunnel meets a room, both of their walls reach the same faces
        std::uint32_t part = 0;
        for (const auto& inside : insides_) {
            const auto rings = bare(inside);
            const auto reaches = [&](At edge) { // a face of the building runs back to this wall there
                const auto& [r, v] = edge;
                return (rings_[r].rear[v] || rings_[r].platform[v] >= 0) && stripAt[r][v].first != nullptr &&
                       std::abs(rings_[r].depthM[v] - inside.depthM) < 1e-9;
            };
            const auto stands = [&](At edge) { return reaches(edge) && !taken.contains(edge); };
            const auto pointAt = [&](Vec2 p) {
                std::optional<At> best;
                double nearest = nearM;
                const auto cell = cellOf(p);
                for (int x = cell.first - 1; x <= cell.first + 1; ++x) {
                    for (int y = cell.second - 1; y <= cell.second + 1; ++y) {
                        const auto found = cells.find({x, y});
                        for (std::size_t k = 0; found != cells.end() && k < found->second.size(); ++k) {
                            const auto v = found->second[k];
                            const double off = math::length(placeOf(v) - p);
                            if (off < nearest && (reaches(v) || reaches(beside(v, -1)))) {
                                nearest = off;
                                best = v;
                            }
                        }
                    }
                }
                return best;
            };
            // The outline with every point of the section it runs over: between two of them its edges lead
            // nowhere or run along the section.
            const auto withPoints = [&](const Ring& outline) {
                Ring full;
                for (std::size_t k = 0; k < outline.size(); ++k) {
                    full.push_back(outline[k]);
                    const auto a = flat(outline[k]), way = flat(outline[(k + 1) % outline.size()]) - a;
                    const double whole = math::length(way);
                    std::vector<std::pair<double, WorldPoint>> between;
                    for (std::uint32_t r = 0; r < rings_.size(); ++r) {
                        for (std::uint32_t v = 0; v < ring(r).ring.size(); ++v) {
                            const auto to = placeOf({r, v}) - a;
                            const double s = math::dot(to, way) / std::max(whole, 1e-12);
                            if (s > nearM && s < whole - nearM &&
                                std::abs(math::cross(to, way)) < nearM * whole &&
                                (reaches({r, v}) || reaches(beside({r, v}, -1)))) {
                                between.emplace_back(s, ring(r).ring[v]);
                            }
                        }
                    }
                    std::ranges::sort(between, {}, &std::pair<double, WorldPoint>::first);
                    for (const auto& [s, point] : between) {
                        full.push_back(point);
                    }
                }
                return full;
            };
            std::vector<std::vector<Vec2>> outlines;
            struct Behind {
                const Strip* strip{};
                std::uint32_t edge{};
            };
            std::vector<Behind> behind; // by edge of the plate
            std::vector<Ring> kept;
            const auto areaOf = [](const Ring& ring) {
                double area = 0;
                for (std::size_t k = 0; k < ring.size(); ++k) {
                    area += math::cross(flat(ring[k]), flat(ring[(k + 1) % ring.size()])) / 2;
                }
                return area;
            };
            double largest = 0;
            for (const auto& ring : rings) {
                const double area = areaOf(ring);
                largest = std::abs(area) > std::abs(largest) ? area : largest;
            }
            for (auto ring : rings) {
                if (std::abs(areaOf(ring)) < leastWallM2) {
                    continue;
                }
                if (largest > 0) { // a tunnel's runs the other way round than a room's
                    std::ranges::reverse(ring);
                }
                ring = withPoints(ring);
                kept.push_back(ring);
                auto& outline = outlines.emplace_back();
                const auto n = ring.size();
                // A face that has a cove ends that far from the section; a slab in the open has none.
                const auto foot = [&](At v, bool cove) {
                    return onPlate(flat(along(rings_[v.first].ring[v.second], rings_[v.first].out[v.second],
                                              cove ? coveAt(v.first, v.second) : 0)));
                };
                std::optional<Vec2> ends, begins; // where the face before ends, where the first begins
                const auto step = [&](Vec2 from, std::optional<Vec2> to, Behind what) {
                    if (ends && math::length(*ends - from) > 1e-6) { // the end of a cove beside a slab
                        outline.push_back(*ends);
                        behind.push_back({});
                    }
                    outline.push_back(from);
                    behind.push_back(what);
                    begins = begins ? begins : from;
                    ends = to;
                };
                const auto joined = [&](At edge) {
                    taken.insert(edge);
                    const auto [r, v] = edge;
                    step(foot(edge, rings_[r].rear[v]), foot(beside(edge, 1), rings_[r].rear[v]),
                         {stripAt[r][v].first, stripAt[r][v].second});
                };
                for (std::size_t k = 0; k < n; ++k) {
                    const auto a = pointAt(flat(ring[k])), b = pointAt(flat(ring[(k + 1) % n]));
                    if (a && a == b) {
                        continue; // the two outlines bend a little otherwise there
                    }
                    std::vector<At> run; // more than one where points of the section lie close together
                    for (auto w = a; w && b && w != b && run.size() < 4 && stands(*w); w = beside(*w, 1)) {
                        run.push_back(*w);
                    }
                    if (!run.empty() && beside(run.back(), 1) == b) {
                        for (const auto& edge : run) {
                            joined(edge);
                        }
                    } else { // it leads nowhere
                        const auto coved = [&](At v) { return bool(rings_[v.first].rear[v.second]); };
                        step(a ? foot(*a, coved(*a) || coved(beside(*a, -1))) : onPlate(flat(ring[k])), {},
                             {});
                    }
                }
                if (ends && math::length(*ends - *begins) > 1e-6) {
                    outline.push_back(*ends);
                    behind.push_back({});
                }
            }
            if (outlines.empty()) {
                ++part;
                continue;
            }
            std::vector<detail::FrameShape> frames;
            for (const auto& window : building_.windows) {
                if (window.roof || std::abs(window.faceM - inside.depthM) > 1e-9 || window.frames.empty()) {
                    continue;
                }
                bool here = false;
                for (const auto& ring : kept) {
                    here ^= holds(ring, window.frames.front().outer.front());
                }
                if (!here) {
                    continue;
                }
                for (std::size_t f = 0; f < window.frames.size(); ++f) {
                    frames.push_back(detail::addFrame(builder_, window, f));
                    std::vector<Vec2> hole;
                    for (const auto p : frames.back().hole) {
                        hole.push_back(onPlate(p));
                    }
                    outlines.push_back(std::move(hole));
                }
            }
            const auto owner = ownerOf(inwards(kept.front()), true);
            const auto wall = builder_.plane({{0, 0, inside.depthM}, {0, 1, 0}, {1, 0, 0}}, outlines,
                                             labelOf({false, Role::Rear, false, inside.depthM, owner}, part),
                                             Closed::Unmodelled);
            for (std::uint32_t e = 0; e < behind.size(); ++e) {
                if (behind[e].strip == nullptr) {
                    builder_.close(wall, e, Closed::Gap);
                    continue;
                }
                const auto& sweep = builder_.sweepOf(behind[e].strip->patch);
                builder_.join(wall, e, behind[e].strip->patch,
                              ShapeBuilder::edgeAtHigh(sweep, behind[e].edge));
            }
            for (auto& frame : frames) {
                if (!frame.patches.empty()) {
                    frame.patches.push_back(wall);
                    builder_.joinCoincident(1e-4, frame.patches);
                }
            }
            for (const auto& box : jambBoxes()) {
                const std::array<WorldPoint, 4> corners{WorldPoint{box.left, box.top},
                                                        {box.right, box.top},
                                                        {box.right, box.bottom},
                                                        {box.left, box.bottom}};
                bool here = false;
                for (const auto& ring : kept) {
                    here ^= holds(ring, {(box.left + box.right) / 2, (box.top + box.bottom) / 2});
                }
                if (here && std::abs(inside.depthM - style_.depthM) < 1e-9) {
                    std::vector<Vec2> foot;
                    for (const auto p : corners) {
                        foot.push_back(onPlate(flat(p)));
                    }
                    builder_.cut(wall, foot, Closed::Unmodelled);
                }
            }
            ++part;
        }
    }
    static WorldPoint inwards(const Ring& ring) {
        const auto a = ring[0], b = ring[1];
        const auto out = detail::leftOf(detail::unit(flat(b) - flat(a)));
        return along({(a.x + b.x) / 2, (a.y + b.y) / 2}, {out.x, out.y}, .1);
    }

    /// Where the jambs at the back of doorways stand.
    std::vector<Bounds> jambBoxes() const {
        std::vector<Bounds> boxes;
        for (const auto& cut : building_.openings) {
            const auto& o = cut.opening;
            const bool side = o.kind == OpeningKind::Passage ||
                              (o.kind == OpeningKind::Entrance && o.other.empty() &&
                               (o.wall == buildings::Wall::Left || o.wall == buildings::Wall::Right));
            if (!side || o.closed || !style_.rounded) {
                continue;
            }
            const double half = jambShare * (cut.box.right - cut.box.left),
                         middle = (cut.box.left + cut.box.right) / 2;
            boxes.push_back({middle - half, middle + half, cut.box.top, cut.box.bottom});
        }
        return boxes;
    }
    /// Where a support meets a line, as places of the plane and of the depth: what of a slab's underside or
    /// of a floor its head and its foot cover.
    /// @param lineAt The line's height at an x; none beside it.
    template <class LineAt>
    std::vector<std::vector<Vec2>> seats(const buildings::Support& support, double depthM,
                                         const LineAt& lineAt) const {
        constexpr double castM = .06, rimM = .1, gapM = .25, stepM = .1; // castM: the grid it was cast on
        std::vector<Vec2> close;                                         // x and depth
        double rim = 0;
        for (const auto& v : support.surface) {
            const std::optional<double> line = lineAt(v.x);
            if (const double off = line ? std::abs(v.y - *line) : 1e30; off < rimM) {
                rim = std::max(rim, double(v.depth));
                if (off < castM) {
                    close.push_back({v.x, v.depth});
                }
            }
        }
        std::ranges::sort(close, {}, &Vec2::x);
        std::vector<std::vector<Vec2>> found;
        for (std::size_t first = 0, last = 0; first < close.size(); first = last) {
            while (++last < close.size() && close[last].x - close[last - 1].x < gapM) {
            }
            const double left = close[first].x, right = close[last - 1].x;
            if (right - left < .02) {
                continue;
            }
            // Its face as it is drawn, and as far behind its rim as that comes forward.
            const auto steps = std::size_t((right - left) / stepM) + 2;
            std::vector<double> face(steps, rim);
            for (std::size_t k = first; k < last; ++k) {
                const double at = (close[k].x - left) / (right - left) * double(steps - 1);
                for (const auto i : {std::size_t(at), std::min(std::size_t(at) + 1, steps - 1)}) {
                    face[i] = std::min(face[i], close[k].y);
                }
            }
            auto& ring = found.emplace_back();
            for (std::size_t i = 0; i < steps; ++i) {
                ring.push_back({left + (right - left) * double(i) / double(steps - 1), face[i]});
            }
            const double back = std::min(2 * rim - std::ranges::min(face), depthM - castM);
            ring.push_back({right, std::max(back, rim + .01)});
            ring.push_back({left, std::max(back, rim + .01)});
        }
        return found;
    }
    /// What stands on a strip, or in it, is cut out of it: the feet and heads of jambs and of supports, the
    /// windows of a roof.
    void standing(const Strip& strip) {
        const auto& from = ring(strip.ring);
        const auto n = from.ring.size();
        const auto stations = strip.count + (strip.whole ? 0u : 1u);
        const bool level =
            strip.what->role == Role::Floor || strip.what->role == Role::Ceiling || strip.what->outside;
        if (!level || strip.whole) {
            return;
        }
        const auto pointAt = [&](std::uint32_t k) { return from.ring[(strip.first + k) % n]; };
        double left = 1e30, right = -1e30, top = 1e30, bottom = -1e30;
        for (std::uint32_t k = 0; k < stations; ++k) {
            left = std::min(left, pointAt(k).x);
            right = std::max(right, pointAt(k).x);
            top = std::min(top, pointAt(k).y);
            bottom = std::max(bottom, pointAt(k).y);
        }
        const auto lanes = buildings::shellRoundSteps + 1 + strip.splits.size();
        // Where on the strip a place lies, `x` along it and `z` back.
        const auto placeOf = [&](double x, double z) {
            std::uint32_t best = 0;
            double share = 0, nearest = 1e30;
            for (std::uint32_t k = 0; k + 1 < stations; ++k) {
                const double a = pointAt(k).x, b = pointAt(k + 1).x;
                const double t = std::abs(b - a) > 1e-9 ? std::clamp((x - a) / (b - a), 0., 1.) : 0.;
                const double off = std::abs(a + (b - a) * t - x);
                if (off < nearest - 1e-9) {
                    nearest = off;
                    best = k;
                    share = t;
                }
            }
            const auto v = (strip.first + best) % n;
            const double round = roundAt(strip.ring, v), cove = coveAt(strip.ring, v);
            const double run = strip.what->depthM - round - cove;
            double lane;
            if (z < round) {
                lane = std::max(0., z / round) * buildings::shellRoundSteps;
            } else if (z < round + run) {
                const double s = (z - round) / run;
                std::size_t k = 0;
                double begins = 0;
                while (k < strip.splits.size() && strip.splits[k] < s) {
                    begins = strip.splits[k++];
                }
                const double ends = k < strip.splits.size() ? strip.splits[k] : 1;
                lane = buildings::shellRoundSteps + double(k) + (s - begins) / (ends - begins);
            } else {
                const double steps = strip.what->rear ? buildings::shellCoveSteps : 1;
                const double s = std::min(1., (z - round - run) / cove);
                lane = double(lanes) + steps * (strip.what->rear ? std::asin(s) / (std::numbers::pi / 2) : s);
            }
            return Vec2{best + share, lane};
        };
        const auto lineAt = [&](double x) -> std::optional<double> {
            for (std::uint32_t k = 0; k + 1 < stations; ++k) {
                const auto a = pointAt(k), b = pointAt(k + 1);
                if (a.x != b.x && x >= std::min(a.x, b.x) && x <= std::max(a.x, b.x)) {
                    return a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
                }
            }
            return {};
        };
        for (const auto& support : building_.supports) {
            for (const auto& seat : seats(support, strip.what->depthM, lineAt)) {
                std::vector<Vec2> hole;
                for (const auto p : seat) {
                    hole.push_back(placeOf(p.x, p.y));
                }
                builder_.cut(strip.patch, hole, Closed::Unmodelled);
            }
        }
        if (!strip.what->outside) {
            for (const auto& box : jambBoxes()) {
                const double line = strip.what->role == Role::Floor ? box.bottom : box.top;
                if (box.right <= left || box.left >= right || line < top - .3 || line > bottom + .3) {
                    continue;
                }
                const double start = std::max(0., style_.depthM - style_.jambM);
                std::vector<Vec2> foot{placeOf(box.left, start), placeOf(box.right, start),
                                       placeOf(box.right, 1e9), placeOf(box.left, 1e9)};
                if (std::abs(foot[0].x - foot[1].x) > 1e-6) {
                    builder_.cut(strip.patch, foot, Closed::Unmodelled);
                }
            }
            return;
        }
        for (const auto& window : building_.windows) {
            for (const auto& frame : window.frames) {
                if (!window.roof || frame.mouth.front().x < left || frame.mouth.front().x > right) {
                    continue;
                }
                // Laid out as the view shows it: as high over the front edge as it lies back.
                std::vector<Vec2> hole;
                bool onIt = false;
                for (const auto p : frame.mouth) {
                    double edge = 1e30;
                    for (std::uint32_t k = 0; k + 1 < stations; ++k) {
                        const auto a = pointAt(k), b = pointAt(k + 1);
                        if (p.x >= std::min(a.x, b.x) && p.x <= std::max(a.x, b.x) && a.x != b.x) {
                            edge = std::min(edge, a.y + (b.y - a.y) * (p.x - a.x) / (b.x - a.x));
                        }
                    }
                    const double z = edge < 1e29 ? (edge - p.y) / options_.viewRise : 0;
                    onIt |= z > 0;
                    hole.push_back(placeOf(p.x, std::max(0., z)));
                }
                if (onIt) {
                    builder_.cut(strip.patch, hole, Closed::Unmodelled);
                }
            }
        }
    }

    const Building& building_;
    const Style& style_;
    const BuildingShapeOptions& options_;
    std::vector<ShellRing> rings_;
    std::vector<buildings::Interior> insides_; ///< By insidesOf().
    std::vector<std::vector<Class>> classes_;
    std::vector<Strip> strips_;
    std::map<std::tuple<Id, Role, std::uint32_t>, std::uint32_t> numbers_;
    std::uint32_t front_ = none;
    ShapeBuilder builder_;
};
} // namespace

std::shared_ptr<const Shape> shapeOf(const Building& building, const Style& style,
                                     const BuildingShapeOptions& options) {
    return Caster(building, style, options).cast();
}
} // namespace prkos::rhizome
