// The branches of a lamp: a tree from every mount to the contacts it holds, led round the glass.
#include "planar.hpp"

#include <algorithm>
#include <functional>
#include <queue>
#include <utility>

namespace prkos::lightFixtures::detail {
namespace {
constexpr std::size_t intervals = 32;            // a curve is cut into
constexpr double wayPoints = 9.4;                // corners of the ways round it lie this far out
constexpr double leastFork = 8.6, forkOut = 8.9; // a fork nearer than the first is moved out to the second
constexpr double clearCut = 6.45;                // a rounded corner of such a way may come this near
constexpr double nearContact = 13; // so near to its own contact a branch may touch its own glass
constexpr double frameInset = 5;   // ways keep this far from the frame

/// A branch while it grows: where its fork lies may still change.
struct Growing {
    Branch branch;
    std::size_t tips{};       ///< How many contacts it leads to.
    std::size_t from{}, to{}; ///< Its ends among the nodes; `to` only of a fork.
};

double pointGap(const Spans& spans, WorldPoint p) {
    double most = -1e300;
    for (std::size_t k = 0; k < spanAxes; ++k) {
        const double at = dot(p, spanAxis(k));
        most = std::max({most, at - spans[k].to, spans[k].from - at});
    }
    return most;
}
std::vector<WorldPoint> curve(WorldPoint a, WorldPoint b, WorldPoint c, WorldPoint d) {
    std::vector<WorldPoint> points;
    points.reserve(intervals + 3);
    for (std::size_t k = 0; k <= intervals; ++k) {
        const double t = double(k) / intervals, u = 1 - t;
        points.push_back(a * (u * u * u) + b * (3 * u * u * t) + c * (3 * u * t * t) + d * (t * t * t));
    }
    return points;
}
/// How far along its line each point lies, from 0 to 1.
std::vector<double> shares(std::span<const WorldPoint> points) {
    std::vector<double> at{0};
    for (std::size_t k = 1; k < points.size(); ++k) {
        at.push_back(at.back() + distance(points[k - 1], points[k]));
    }
    const double whole = std::max(at.back(), 1e-12);
    for (double& share : at) {
        share /= whole;
    }
    return at;
}

class Grower {
public:
    Grower(const PlanInput& given, LampPlan& into) : input(given), shape(given.shape), plan(into) {
        for (std::size_t i = 0; i < plan.glass.size(); ++i) {
            obstacles.push_back(obstacleOf(plan.glass[i]));
            spans.push_back(spansOf(plan.glass[i].rim));
            for (const auto& contact : plan.glass[i].contacts) {
                tips.push_back({contact, i});
            }
        }
        for (const auto& ring : input.blocked) {
            obstacles.push_back(obstacleOf(ring));
            spans.push_back(spansOf(ring));
        }
    }

    void run() {
        for (std::size_t mount = 0; mount < input.mounts.size(); ++mount) {
            std::vector<std::size_t> held;
            for (std::size_t tip = 0; tip < tips.size(); ++tip) {
                if (tips[tip].at.mount == mount) {
                    held.push_back(tip);
                }
            }
            if (!held.empty()) { // a mount that holds nothing grows nothing
                const auto& [foot, inward, hidden] = input.mounts[mount];
                nodes.push_back(foot);
                grow(mount, nodes.size() - 1, std::atan2(inward.x, inward.y), held, true);
            }
        }
        reroute();
        join();
        for (auto& [branch, count, from, to] : growing) {
            plan.branches.push_back(std::move(branch));
        }
        check();
        seat();
    }

private:
    struct Tip {
        GlassContact at;
        std::size_t glass{};
    };

    double radius(const Growing& of, double share) const {
        const double size = (1.6 + .038 * shape.thick) * (.78 + .18 * std::sqrt(double(of.tips)));
        const double r = size * (1 - .3 * share) +
                         (of.branch.root ? input.flare * std::pow(1 - share, 9) : 0) +
                         (of.tips == 1 ? 2 * std::pow(share, 7) : 0);
        return of.branch.rerouted ? std::min(r, 5.05 + input.flare * std::pow(1 - share, 12)) : r;
    }
    void setRadii(Growing& of) const {
        of.branch.radii.clear();
        for (const double share : shares(of.branch.points)) {
            of.branch.radii.push_back(radius(of, share));
        }
    }
    /// How much a point too near to glass counts against a curve.
    double crowding(WorldPoint p, std::optional<std::size_t> own) const {
        double sum = 0;
        for (std::size_t i = 0; i < spans.size(); ++i) {
            if (i != own) {
                const double lacking = std::max(0., 7 - pointGap(spans[i], p));
                sum += lacking * lacking;
            }
        }
        return sum;
    }

    /// Steps from a node to all of `held`: straight to the only one, else to a fork and on from there.
    void grow(std::size_t mount, std::size_t from, double way, const std::vector<std::size_t>& held,
              bool root) {
        const WorldPoint at = nodes[from];
        WorldPoint middle{};
        for (const auto tip : held) {
            middle = middle + tips[tip].at.point;
        }
        middle = middle * (1. / double(held.size()));
        const double aim = root ? way : way + .62 * turn(heading(at, middle) - way);
        std::vector<WorldPoint> best;
        double least = 1e300;
        if (held.size() == 1) {
            const Tip& tip = tips[held.front()];
            const double far = distance(at, tip.at.point);
            for (const double swing : {0., .62, -.62, 1.18, -1.18, 1.67, -1.67}) {
                const double off = swing * (root ? .36 : 1);
                auto points =
                    curve(at, along(at, aim + off, far * (.29 + .0024 * shape.bend + .17 * std::abs(off))),
                          tip.at.point + tip.at.normal * std::min(.45 * far, 39.), tip.at.point);
                double cost = 16 * off * off;
                for (std::size_t k = 3; k <= 30; k += 3) {
                    cost += crowding(points[k], tip.glass);
                }
                if (cost < least - 1e-12) {
                    least = cost;
                    best = std::move(points);
                }
            }
            add(mount, from, std::move(best), held, root, held.front());
            return;
        }
        double nearest = 1e300;
        for (const auto tip : held) {
            nearest = std::min(nearest, distance(at, tips[tip].at.point));
        }
        // What of the way nobody sees is not the place for a fork.
        const double hidden = root ? std::min(input.mounts[mount].hidden, .8 * nearest) : 0;
        const double far = std::max(9., hidden + (nearest - hidden) * (.23 + .0043 * shape.forkAt));
        for (const double off : {0., .45, -.45, .95, -.95}) {
            const WorldPoint fork = along(at, aim + off, far);
            auto points =
                curve(at, along(at, aim, .44 * far), along(fork, aim + .72 * off, -.29 * far), fork);
            double cost = 52 * off * off;
            for (const std::size_t k : {8, 16, 24, 32}) {
                cost += crowding(points[k], {});
            }
            if (cost < least - 1e-12) {
                least = cost;
                best = std::move(points);
            }
        }
        // The two branches go on the way the last pieces of this one went, side by side as their contacts
        // lie.
        const WorldPoint fork = best.back();
        const double onwards = heading(best[intervals - 4], fork);
        auto sorted = held;
        std::ranges::stable_sort(
            sorted, {}, [&](std::size_t tip) { return turn(heading(fork, tips[tip].at.point) - onwards); });
        nodes.push_back(fork);
        const std::size_t node = nodes.size() - 1;
        add(mount, from, std::move(best), held, root, {});
        growing.back().to = node;
        const auto half = sorted.begin() + std::ptrdiff_t(sorted.size() / 2);
        grow(mount, node, onwards, {sorted.begin(), half}, false);
        grow(mount, node, onwards, {half, sorted.end()}, false);
    }
    void add(std::size_t mount, std::size_t from, std::vector<WorldPoint> points,
             const std::vector<std::size_t>& held, bool root, std::optional<std::size_t> tip) {
        Growing& next = growing.emplace_back();
        next.branch = {.mount = mount,
                       .tip = tip,
                       .rerouted = false,
                       .root = root,
                       .points = std::move(points),
                       .radii = {}};
        next.tips = held.size();
        next.from = from;
        setRadii(next);
    }

    /// Whether the last piece of a branch lies in the seat of its own contact.
    static bool inSeat(WorldPoint a, WorldPoint b, const GlassContact& contact) {
        const WorldPoint before =
            (distance(b, contact.point) <= distance(a, contact.point) ? a : b) - contact.point;
        return distance(a, contact.point) <= nearContact && distance(b, contact.point) <= nearContact &&
               dot(before, contact.normal) >= .55 * length(before);
    }
    /// What a branch keeps clear of: all glass, and all that is blocked unless it starts there.
    struct Way {
        const Tip* tip{};
        std::vector<bool> ignored;
    };
    Way wayOf(const Growing& of) const {
        Way way{of.branch.tip ? &tips[*of.branch.tip] : nullptr, std::vector<bool>(obstacles.size())};
        for (std::size_t i = plan.glass.size(); i < obstacles.size(); ++i) {
            way.ignored[i] = of.branch.root && obstacles[i].gap(nodes[of.from]) < forkOut;
        }
        return way;
    }
    bool clear(WorldPoint a, WorldPoint b, double by, const Way& way, bool cutting = false) const {
        for (std::size_t i = 0; i < obstacles.size(); ++i) {
            if (way.ignored[i] || !obstacles[i].meets(a, b, by, by)) {
                continue;
            }
            const bool own = way.tip && way.tip->glass == i;
            if (!own || !(inSeat(a, b, way.tip->at) ||
                          (cutting && std::min(distance(a, way.tip->at.point),
                                               distance(b, way.tip->at.point)) <= nearContact))) {
                return false;
            }
        }
        return true;
    }

    /// Where a way round the obstacles may bend: the corners of each, moved out.
    std::vector<WorldPoint> bendsOfWays() const {
        std::vector<WorldPoint> bends;
        for (const auto& [lines] : obstacles) {
            for (std::size_t k = 0; k < lines.size(); ++k) {
                const auto& [n, at] = lines[k];
                const auto& [m, next] = lines[(k + 1) % lines.size()];
                const double d = cross(n, m);
                if (std::abs(d) < 1e-9) {
                    continue;
                }
                const double p = at + wayPoints, q = next + wayPoints;
                const WorldPoint bend{(p * m.y - q * n.y) / d, (n.x * q - m.x * p) / d};
                if (bend.x >= frameInset && bend.x <= input.width - frameInset && bend.y >= frameInset &&
                    bend.y <= input.height - frameInset &&
                    std::ranges::all_of(obstacles, [&](const auto& o) { return o.gap(bend) >= clearWay; })) {
                    bends.push_back(bend);
                }
            }
        }
        return bends;
    }
    /// The shortest way over points that see each other (A*), without the point it starts at; empty: there is
    /// none.
    std::vector<WorldPoint> shortest(WorldPoint a, WorldPoint b, const std::vector<WorldPoint>& bends,
                                     const Way& way) const {
        std::vector<WorldPoint> points{a, b};
        points.insert(points.end(), bends.begin(), bends.end());
        std::vector<double> cost(points.size(), 1e300);
        std::vector<std::size_t> before(points.size(), points.size());
        std::vector<bool> done(points.size());
        using Entry = std::pair<double, std::size_t>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
        cost[0] = 0;
        open.push({distance(a, b), 0});
        while (!open.empty()) {
            const std::size_t at = open.top().second;
            open.pop();
            if (done[at]) {
                continue;
            }
            done[at] = true;
            if (at == 1) {
                std::vector<WorldPoint> found;
                for (std::size_t k = 1; k != 0; k = before[k]) {
                    found.push_back(points[k]);
                }
                std::ranges::reverse(found);
                return found;
            }
            for (std::size_t k = 1; k < points.size(); ++k) {
                const double next = cost[at] + distance(points[at], points[k]);
                if (!done[k] && next < cost[k] - 1e-9 && clear(points[at], points[k], clearWay, way)) {
                    cost[k] = next;
                    before[k] = at;
                    open.push({next + distance(points[k], b), k});
                }
            }
        }
        return {};
    }

    /// Forks too near to glass move out, and every branch that passes over glass or whose fork moved finds
    /// a way round.
    void reroute() {
        std::vector<bool> moved(nodes.size());
        for (const auto& of : growing) {
            if (of.branch.tip) {
                continue;
            }
            const WorldPoint fork = nodes[of.to];
            WorldPoint best = fork;
            double least = 1e300;
            for (const auto& near : obstacles) {
                if (near.gap(fork) >= leastFork) {
                    continue;
                }
                for (const auto& line : near.lines) {
                    const double by = line.at + forkOut - dot(fork, line.normal);
                    const WorldPoint to = fork + line.normal * by;
                    if (std::abs(by) < least && std::ranges::all_of(obstacles, [&](const auto& o) {
                            return o.gap(to) >= leastFork;
                        })) {
                        least = std::abs(by);
                        best = to;
                    }
                }
            }
            if (least < 1e300) {
                nodes[of.to] = best;
                moved[of.to] = true;
            }
        }
        std::optional<std::vector<WorldPoint>> bends; // worked out for the first branch that needs them
        for (auto& of : growing) {
            Branch& branch = of.branch;
            const Way way = wayOf(of);
            bool free = !moved[of.from] && !(!branch.tip && moved[of.to]);
            for (std::size_t k = 1; free && k < branch.points.size(); ++k) {
                free = clear(branch.points[k - 1], branch.points[k], clearWay, way);
            }
            if (free) {
                continue;
            }
            if (!bends) {
                bends = bendsOfWays();
            }
            const WorldPoint start = nodes[of.from], end = branch.tip ? branch.points.back() : nodes[of.to];
            std::vector<WorldPoint> path{start};
            if (branch.root) { // it leaves the wall the way it grows
                path.push_back(start +
                               input.mounts[branch.mount].inward * std::min(11., .27 * distance(start, end)));
            }
            const WorldPoint before = way.tip ? end + way.tip->at.normal * 10 : end;
            const auto round = shortest(path.back(), before, *bends, way);
            if (round.empty()) {
                plan.problems.push_back(
                    {.kind = PlanProblem::Kind::NoWay, .mount = branch.mount, .tip = branch.tip});
                continue;
            }
            path.insert(path.end(), round.begin(), round.end());
            if (way.tip) {
                path.push_back(end);
            }
            for (int pass = 0; pass < 3; ++pass) {
                path = cutCorners(path, way);
            }
            branch.straight = std::exchange(branch.points, std::move(path));
            branch.rerouted = true;
            setRadii(of);
        }
    }
    std::vector<WorldPoint> cutCorners(const std::vector<WorldPoint>& path, const Way& way) const {
        std::vector<WorldPoint> cut{path.front()};
        for (std::size_t k = 1; k + 1 < path.size(); ++k) {
            const WorldPoint a = lerp(path[k], path[k - 1], .29), b = lerp(path[k], path[k + 1], .29);
            if (clear(a, b, clearCut, way, true)) {
                cut.push_back(a);
                cut.push_back(b);
            } else {
                cut.push_back(path[k]);
            }
        }
        cut.push_back(path.back());
        return cut;
    }

    /// Branches of two mounts that cross get one common point.
    void join() {
        struct Cut {
            std::size_t piece;
            double share;
            WorldPoint at;
        };
        std::vector<std::vector<Cut>> cuts(growing.size());
        for (std::size_t a = 0; a < growing.size(); ++a) {
            for (std::size_t b = a + 1; b < growing.size(); ++b) {
                const auto &p = growing[a].branch, &q = growing[b].branch;
                if (p.mount == q.mount) {
                    continue;
                }
                for (std::size_t i = 1; i < p.points.size(); ++i) {
                    for (std::size_t j = 1; j < q.points.size(); ++j) {
                        const WorldPoint u = p.points[i] - p.points[i - 1], v = q.points[j] - q.points[j - 1],
                                         between = q.points[j - 1] - p.points[i - 1];
                        const double d = cross(u, v);
                        if (std::abs(d) < 1e-12) {
                            continue;
                        }
                        const double s = cross(between, v) / d, t = cross(between, u) / d;
                        if (s >= 0 && s <= 1 && t >= 0 && t <= 1) {
                            const WorldPoint at = p.points[i - 1] + u * s;
                            plan.crossings.push_back({at, a, b, WorldPoint{-u.y, u.x} * (1 / length(u))});
                            cuts[a].push_back({i, s, at});
                            cuts[b].push_back({j, t, at});
                        }
                    }
                }
            }
        }
        std::ranges::sort(plan.crossings, {}, [](const Crossing& c) { return std::pair(c.at.x, c.at.y); });
        for (std::size_t a = 0; a < growing.size(); ++a) {
            Branch& branch = growing[a].branch;
            const auto at = shares(branch.points);
            std::ranges::sort(cuts[a], std::greater{},
                              [](const Cut& c) { return std::pair(c.piece, c.share); });
            for (const auto& [piece, share, point] : cuts[a]) { // from the end, so that places stay right
                const auto k = std::ptrdiff_t(piece);
                branch.radii.insert(branch.radii.begin() + k,
                                    radius(growing[a], at[piece - 1] + (at[piece] - at[piece - 1]) * share));
                branch.points.insert(branch.points.begin() + k, point);
            }
        }
    }

    /// The branches as thick as they are must not touch glass they do not hold.
    void check() {
        for (const auto& branch : plan.branches) {
            for (std::size_t i = 0; i < plan.glass.size(); ++i) {
                if (branch.tip && tips[*branch.tip].glass == i) {
                    continue;
                }
                for (std::size_t k = 1; k < branch.points.size(); ++k) {
                    if (obstacles[i].meets(branch.points[k - 1], branch.points[k], branch.radii[k - 1],
                                           branch.radii[k])) {
                        plan.problems.push_back({.kind = PlanProblem::Kind::TouchesGlass,
                                                 .mount = branch.mount,
                                                 .tip = branch.tip,
                                                 .glass = i});
                        break;
                    }
                }
            }
        }
    }

    /// The ends of the branches spread along the rims, thinning out.
    void seat() {
        for (const auto& branch : plan.branches) {
            if (!branch.tip) {
                continue;
            }
            const Tip& tip = tips[*branch.tip];
            const Glass& glass = plan.glass[tip.glass];
            const double whole = std::min(25., glass.radius * (.27 + .0105 * shape.wrap)),
                         thick = branch.radii.back();
            for (const std::size_t step : {std::size_t(1), rimPoints - 1}) {
                Seat seat{.tip = *branch.tip, .points = {tip.at.point}, .radii = {thick}};
                double gone = 0;
                for (std::size_t k = tip.at.index; gone < whole;) {
                    k = (k + step) % rimPoints;
                    const WorldPoint from = seat.points.back();
                    const double far = distance(from, glass.rim[k]);
                    const WorldPoint to =
                        far > whole - gone ? lerp(from, glass.rim[k], (whole - gone) / far) : glass.rim[k];
                    gone = far > whole - gone ? whole : gone + far;
                    seat.points.push_back(to);
                    seat.radii.push_back(.51 + (thick - .51) * std::pow(std::max(0., 1 - gone / whole), 1.5));
                }
                plan.seats.push_back(std::move(seat));
            }
        }
    }

    const PlanInput& input;
    const Shape& shape;
    LampPlan& plan;
    std::vector<Obstacle> obstacles; ///< The glass, then what is blocked.
    std::vector<Spans> spans;        ///< Of the same.
    std::vector<Tip> tips;
    std::vector<WorldPoint> nodes; ///< Mounts and forks.
    std::vector<Growing> growing;
};
} // namespace

void growBranches(const PlanInput& input, LampPlan& plan) {
    Grower(input, plan).run();
}
} // namespace prkos::lightFixtures::detail
