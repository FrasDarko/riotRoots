#include "planner.hpp"
#include "riot/local_seed.hpp"
#include "sections.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace riot::organic {
namespace {
using Clock = std::chrono::steady_clock;
using Candidates = std::vector<const Mount*>;
constexpr double infinity = std::numeric_limits<double>::infinity();
// The planner tries sections speculatively. Charge even discarded castings to the section timer.
class Measurement {
public:
    explicit Measurement(double* accumulator) : target(accumulator) {
        if (target) {
            start = Clock::now();
        }
    }
    ~Measurement() {
        if (target) {
            *target += std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        }
    }

private:
    double* target;
    Clock::time_point start;
};
bool touches(WorldPoint a, WorldPoint b) {
    return std::hypot(a.x - b.x, a.y - b.y) < 1e-6;
}
void validate(const Input& input) {
    auto valid = [](WorldPoint p) { return std::abs(p.x) < 1e6 && std::abs(p.y) < 1e6; };
    std::set<Id> ids;
    auto claim = [&](const Id& id) {
        if (id.empty() || !ids.insert(id).second) {
            throw std::invalid_argument("Expected a unique nonempty ID");
        }
    };
    if (input.paths.size() > 80 || input.anchors.size() > 80 || input.reservations.size() > 80) {
        throw std::invalid_argument("Organic group exceeds 80 items");
    }
    for (const auto& p : input.paths) {
        claim(p.id);
        if (p.points.size() < 2 || p.points.size() > 256) {
            throw std::invalid_argument("Invalid tread vertex count");
        }
        double minY = infinity, maxY = -infinity;
        for (size_t i = 0; i < p.points.size(); ++i) {
            const auto q = p.points[i];
            if (!valid(q) || (i && q.x - p.points[i - 1].x < minimumPointSpacingM)) {
                throw std::invalid_argument("Invalid metric tread");
            }
            minY = std::min(minY, q.y);
            maxY = std::max(maxY, q.y);
        }
        if (p.points.back().x - p.points.front().x > 100 || maxY - minY > 100) {
            throw std::invalid_argument("Tread exceeds 100 meters");
        }
    }
    for (const auto& a : input.anchors) {
        claim(a.id);
        if (a.kind != "mount" || !valid(a.position)) {
            throw std::invalid_argument("Invalid mounting point");
        }
    }
    for (const auto& r : input.reservations) {
        claim(r.id);
        const auto b = r.bounds;
        if (!valid({b.left, b.top}) || !valid({b.right, b.bottom}) || b.left >= b.right ||
            b.top >= b.bottom) {
            throw std::invalid_argument("Invalid reservation");
        }
    }
}
double noise(std::uint32_t seed, std::initializer_list<SeedKey> keys) {
    auto value = localSeed(seed, keys);
    value = (value ^ (value >> 16)) * 0x21f0aaadu;
    value = (value ^ (value >> 15)) * 0x735a2d97u;
    return (value ^ (value >> 15)) / 4294967296.;
}
Candidates layout(Candidates candidates, double left, double right, std::uint32_t seed, const Id& pathId,
                  const std::set<Id>& used) {
    std::sort(candidates.begin(), candidates.end(), [](auto a, auto b) {
        return a->position.x == b->position.x ? a->id < b->id : a->position.x < b->position.x;
    });
    struct State {
        double score = infinity;
        Candidates chain;
    };
    std::vector<State> states;
    // Dynamic programming over ordered bearings: keep the cheapest complete prefix reaching each X.
    for (size_t i = 0; i < candidates.size(); ++i) {
        const auto a = candidates[i];
        const double x = a->position.x;
        const double cost =
            1.25 + .50 * noise(seed, {pathId, a->id, u"choice"}) - (used.contains(a->id) ? .22 : 0);
        State best;
        if (x <= left + 7.6) {
            best = {cost + std::abs(x - left) / 7.6 * .38, {a}};
        }
        for (size_t j = 0; j < i; ++j) {
            const double gap = x - candidates[j]->position.x;
            if (states[j].chain.empty() || gap < 1.65 || gap > 16.5) {
                continue;
            }
            const double ratio = gap / 16.5, score = states[j].score + cost + ratio * ratio * .66;
            if (score < best.score) {
                best = {score, states[j].chain};
                best.chain.push_back(a);
            }
        }
        states.push_back(std::move(best));
    }
    const State* best = nullptr;
    for (const auto& s : states) {
        if (s.chain.empty() || s.chain.back()->position.x < right - 7.6) {
            continue;
        }
        if (!best || s.score + std::abs(s.chain.back()->position.x - right) * .06 - best->score -
                             std::abs(best->chain.back()->position.x - right) * .06 <
                         0) {
            best = &s;
        }
    }
    return best ? best->chain : Candidates{};
}

struct Arch {
    const Mount* left;
    const Mount* right;
    double x;
};
struct Target {
    Part part;
    int arch;
};
struct Bearing {
    const Mount* anchor;
    std::vector<Target> targets;
    bool direct;
    double top;
};
struct Plan {
    std::vector<Bearing> mounts;
    std::vector<Arch> arches;
};
struct Station {
    const Mount* anchor;
    double top;
    std::vector<size_t> joints;
};
struct Build {
    Timings* times;
    Structure world{};
    std::vector<Bounds> boxes;
    std::vector<Station> stations;
    std::set<Id> used;

    Station* findStation(const Mount* anchor) {
        for (auto& station : stations) {
            if (station.anchor == anchor) {
                return &station;
            }
        }
        return nullptr;
    }
    std::optional<Plan> propose(const Path& path, Candidates options, std::string& reason) {
        const double left = path.points.front().x, right = path.points.back().x;
        std::set<Id> omittedArches;
        while (!options.empty()) {
            auto chain = layout(options, left, right, world.seed, path.id, used);
            if (chain.empty()) {
                break;
            }
            Plan plan;
            std::set<const Mount*> invalid;
            bool retryArches = false;
            for (size_t i = 1; i < chain.size(); ++i) {
                const auto a = chain[i - 1], b = chain[i];
                const double gap = b->position.x - a->position.x;
                if (gap >= 5 && a->position.x >= left && b->position.x <= right &&
                    !omittedArches.contains(mountId(a->id, b->id))) {
                    plan.arches.push_back(
                        {a, b,
                         a->position.x +
                             gap * (.41 + .18 * noise(world.seed, {path.id, a->id, b->id, u"crown"}))});
                }
            }
            for (size_t i = 0; i < chain.size(); ++i) {
                const auto a = chain[i];
                const auto foot = a->position;
                struct Arm {
                    double tip, drop, entropy;
                    int arch;
                };
                std::vector<Arm> arms;
                for (int side : {-1, 1}) {
                    const double extent =
                        side < 0 ? (i ? (foot.x + chain[i - 1]->position.x) / 2 : left)
                                 : (i + 1 < chain.size() ? (foot.x + chain[i + 1]->position.x) / 2 : right);
                    int arch = -1;
                    for (size_t j = 0; j < plan.arches.size(); ++j) {
                        if ((side < 0 ? plan.arches[j].right : plan.arches[j].left) == a) {
                            arch = static_cast<int>(j);
                            break;
                        }
                    }
                    const double reach = (extent - foot.x) * side;
                    if (arch < 0 && reach < 1.3) {
                        continue;
                    }
                    const double entropy = noise(world.seed, {path.id, a->id, std::int64_t(side)});
                    const double inset = right - left < 1 ? 0 : .16;
                    const double tip = arch >= 0 ? plan.arches[arch].x
                                                 : clampValue(foot.x + side * reach * (.67 + .27 * entropy),
                                                              left + inset, right - inset);
                    const double h = foot.y - std::max(profile(path, tip), profile(path, foot.x)) - .43;
                    if ((tip - foot.x) * side < .60 || h < .55) {
                        continue;
                    }
                    arms.push_back(
                        {tip, std::min({h * .81, 6., .55 + std::abs(tip - foot.x) * (.50 + .33 * entropy)}),
                         entropy, arch});
                }
                // Paired shoulders share one neck height, but an arch rejected by either foot must be
                // retried.
                const double neck = arms.size() == 2
                                        ? std::min({.95, (foot.y - profile(path, foot.x) - .285) * .16,
                                                    arms[0].drop * .32, arms[1].drop * .32})
                                        : 0;
                Bearing bearing{a, {}, false, infinity};
                for (auto arm : arms) {
                    Part part;
                    {
                        Measurement m(times ? &times->sectionsMs : nullptr);
                        part = shoulder(path, *a, arm.tip, arm.drop, arm.arch >= 0, arm.entropy, neck);
                    }
                    const bool reserved = blocked(part.outline, boxes);
                    if (reserved || std::any_of(part.outline.begin(), part.outline.end(),
                                                [&](auto q) { return q.y >= foot.y; })) {
                        if (arm.arch >= 0) {
                            const auto arch = plan.arches[arm.arch];
                            omittedArches.insert(mountId(arch.left->id, arch.right->id));
                            retryArches = true;
                        }
                        invalid.insert(a);
                        reason = reserved ? "reserved-support" : "shallow";
                        break;
                    }
                    bearing.top = std::min(bearing.top, *part.neckY + .07);
                    bearing.targets.push_back({std::move(part), arm.arch});
                }
                const bool inner = foot.x >= left && foot.x <= right;
                if (bearing.targets.empty() && !inner) {
                    invalid.insert(a);
                    continue;
                }
                bearing.direct = bearing.targets.empty() || (inner && bearing.targets.size() == 1);
                if (bearing.direct) {
                    bearing.top = std::min(bearing.top, profile(path, foot.x) + .24);
                }
                const auto existing = findStation(a);
                const double higher = std::min(bearing.top, existing ? existing->top : infinity);
                bool obstructed = higher >= foot.y;
                if (!obstructed) {
                    Part trunk;
                    {
                        Measurement m(times ? &times->sectionsMs : nullptr);
                        trunk = column(*a, higher);
                    }
                    obstructed = blocked(trunk.outline, boxes);
                }
                if (obstructed) {
                    invalid.insert(a);
                    reason = "reserved-support";
                    continue;
                }
                plan.mounts.push_back(std::move(bearing));
            }
            if (retryArches) {
                continue;
            }
            if (!invalid.empty()) {
                std::erase_if(options, [&](auto a) { return invalid.contains(a); });
                continue;
            }
            std::vector<double> seats;
            for (const auto& b : plan.mounts) {
                for (const auto& t : b.targets) {
                    seats.push_back(t.part.guide.back().x);
                }
                if (b.direct) {
                    seats.push_back(b.anchor->position.x);
                }
            }
            std::sort(seats.begin(), seats.end());
            if (seats.empty() || seats.front() - left > 6.7 || right - seats.back() > 6.7 ||
                std::adjacent_find(seats.begin(), seats.end(),
                                   [](double a, double b) { return b - a > 16.5; }) != seats.end()) {
                reason = "span";
                break;
            }
            return plan;
        }
        return std::nullopt;
    }
    size_t node(Id id, std::string kind, WorldPoint p) {
        world.graph.nodes.push_back({std::move(id), std::move(kind), p, 0, {}});
        return world.graph.nodes.size() - 1;
    }
    void edge(std::string kind, size_t from, size_t to, Ring points) {
        const auto& a = world.graph.nodes[from];
        auto& b = world.graph.nodes[to];
        Id tag(kind.begin(), kind.end());
        world.graph.edges.push_back({compositeId({tag, a.id, b.id}), kind, a.id, b.id, std::move(points)});
        ++b.required;
    }
    size_t joint(const Mount* a, WorldPoint q, const Id& pathId, const Id& role) {
        auto* station = findStation(a);
        if (!station) {
            stations.push_back({a, a->position.y, {}});
            station = &stations.back();
        }
        station->top = std::min(station->top, q.y);
        for (auto index : station->joints) {
            if (touches(world.graph.nodes[index].position, q)) {
                return index;
            }
        }
        auto index = node(compositeId({u"fork", a->id, pathId, role}), "junction", q);
        station->joints.push_back(index);
        return index;
    }
    void commit(const Path& path, Plan& plan, Part beam) {
        Measurement m(times ? &times->graphMs : nullptr);
        std::vector<size_t> contacts;
        std::map<int, size_t> crowns;
        Decision decision{path.id, {}, {}, static_cast<int>(plan.arches.size())};
        // Publish a proposal only after all its bearings clear reservations. Both arch legs share one seat.
        for (auto& bearing : plan.mounts) {
            const auto a = bearing.anchor;
            used.insert(a->id);
            decision.anchors.push_back(a->id);
            if (bearing.direct) {
                contacts.push_back(
                    joint(a, {a->position.x, profile(path, a->position.x) + .24}, path.id, u"bearing"));
            }
            for (auto& t : bearing.targets) {
                auto& part = t.part;
                size_t seat;
                if (t.arch >= 0 && crowns.contains(t.arch)) {
                    seat = crowns.at(t.arch);
                } else {
                    seat = node(compositeId({u"seat", path.id, a->id, part.id}), "seat", part.guide.back());
                    contacts.push_back(seat);
                    if (t.arch >= 0) {
                        crowns[t.arch] = seat;
                    }
                }
                const auto fork = joint(a, part.guide.front(), path.id, part.id);
                edge(part.kind, fork, seat, Ring(part.guide.begin(), part.guide.end()));
                world.parts.push_back(std::move(part));
                ++decision.branches;
            }
            auto* station = findStation(a);
            station->top = std::min(station->top, bearing.top);
        }
        const double center = (path.points.front().x + path.points.back().x) / 2;
        auto target =
            node(compositeId({u"platform", path.id}), "platform", {center, profile(path, center) + .24});
        for (auto index : contacts) {
            auto origin = world.graph.nodes[index].position;
            Ring points;
            for (auto p : path.points) {
                if (p.x > std::min(origin.x, center) && p.x < std::max(origin.x, center)) {
                    points.push_back({p.x, p.y + .24});
                }
            }
            if (origin.x > center) {
                std::reverse(points.begin(), points.end());
            }
            points.insert(points.begin(), origin);
            points.push_back(world.graph.nodes[target].position);
            edge("girder", index, target, std::move(points));
        }
        world.parts.push_back(std::move(beam));
        world.built.push_back(path.id);
        decision.contacts = static_cast<int>(contacts.size());
        world.decisions.push_back(std::move(decision));
    }
};
} // namespace
std::vector<Id> invalidSupports(const Graph& graph, std::span<const Mount> anchors) {
    std::map<Id, const Node*> nodes;
    std::map<Id, const Mount*> roots;
    std::map<Id, std::vector<const Edge*>> incoming;
    std::set<Id> good, visiting;
    std::vector<Id> invalid;
    for (const auto& n : graph.nodes) {
        nodes[n.id] = &n;
    }
    for (const auto& a : anchors) {
        roots[a.id] = &a;
    }
    for (const auto& e : graph.edges) {
        if (!nodes.contains(e.from) || !nodes.contains(e.to)) {
            invalid.push_back(e.id);
        }
        incoming[e.to].push_back(&e);
    }
    // A seat depending on two feet is rooted only when every required incoming limb physically meets it.
    std::function<bool(const Node&)> rooted = [&](const Node& n) {
        if (good.contains(n.id)) {
            return true;
        }
        if (!visiting.insert(n.id).second) {
            return false;
        }
        const auto& edges = incoming[n.id];
        bool ok = false;
        if (n.kind == "anchor") {
            auto r = roots.find(n.anchorId);
            ok = edges.empty() && r != roots.end() && r->second->kind == "mount" &&
                 touches(n.position, r->second->position);
        } else {
            ok = !edges.empty() && static_cast<int>(edges.size()) == n.required;
            for (auto e : edges) {
                auto a = nodes.find(e->from);
                if (!ok || e->points.size() < 2 || a == nodes.end() ||
                    !touches(e->points.front(), a->second->position) ||
                    !touches(e->points.back(), n.position) || !rooted(*a->second)) {
                    ok = false;
                    break;
                }
            }
        }
        visiting.erase(n.id);
        if (ok) {
            good.insert(n.id);
        }
        return ok;
    };
    for (const auto& n : graph.nodes) {
        if (!rooted(n)) {
            invalid.push_back(n.id);
        }
    }
    return invalid;
}
Structure planStructure(const Input& input, Timings* times) {
    Clock::time_point start;
    if (times) {
        *times = {};
        start = Clock::now();
    }
    validate(input);
    Build build{times, {}, {}, {}, {}};
    auto& world = build.world;
    world.seed = input.seed;
    world.gameplay = input.paths;
    for (const auto& r : input.reservations) {
        build.boxes.push_back(r.bounds);
    }
    auto lowest = [](const Path& p) {
        double y = -infinity;
        for (auto q : p.points) {
            y = std::max(y, q.y);
        }
        return y;
    };
    std::sort(world.gameplay.begin(), world.gameplay.end(), [&](const Path& a, const Path& b) {
        return lowest(a) == lowest(b) ? a.id < b.id : lowest(a) > lowest(b);
    });
    for (const auto& path : world.gameplay) {
        Part beam;
        {
            Measurement m(times ? &times->sectionsMs : nullptr);
            beam = girder(path);
        }
        std::string reason = "reserved-deck";
        if (!blocked(beam.outline, build.boxes)) {
            Candidates options;
            for (const auto& a : input.anchors) {
                const auto p = a.position;
                const double height = p.y - profile(path, p.x);
                if (p.x >= path.points.front().x - 5 && p.x <= path.points.back().x + 5 && height > 1.05 &&
                    height < 64) {
                    options.push_back(&a);
                }
            }
            reason = options.empty() ? "no-anchor" : "span";
            auto plan = build.propose(path, std::move(options), reason);
            if (plan) {
                build.commit(path, *plan, std::move(beam));
                continue;
            }
        }
        world.decisions.push_back({path.id, reason, {}});
    }
    for (auto& station : build.stations) {
        const auto a = station.anchor;
        {
            Measurement m(times ? &times->sectionsMs : nullptr);
            world.parts.push_back(column(*a, station.top));
        }
        Measurement m(times ? &times->graphMs : nullptr);
        auto last = build.node(compositeId({u"root", a->id}), "anchor", a->position);
        world.graph.nodes[last].anchorId = a->id;
        std::sort(station.joints.begin(), station.joints.end(), [&](size_t i, size_t j) {
            const auto& n = world.graph.nodes[i];
            const auto& other = world.graph.nodes[j];
            return n.position.y == other.position.y ? n.id < other.id : n.position.y > other.position.y;
        });
        for (auto joint : station.joints) {
            build.edge("column", last, joint,
                       {world.graph.nodes[last].position, world.graph.nodes[joint].position});
            last = joint;
        }
    }
    // Protect metal around actual joints after all floors have contributed their contacts.
    std::vector<Bounds> joints;
    for (const auto& n : world.graph.nodes) {
        if (n.kind == "junction" || n.kind == "seat") {
            auto p = n.position;
            joints.push_back({p.x - .16, p.x + .16, p.y - .16, p.y + .16});
        }
    }
    for (auto& part : world.parts) {
        std::erase_if(part.holes, [&](const Ring& ring) { return blocked(ring, joints); });
    }
    {
        Measurement m(times ? &times->graphMs : nullptr);
        if (!invalidSupports(world.graph, input.anchors).empty()) {
            throw std::logic_error("Broken support chain");
        }
    }
    if (times) {
        times->planningMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count() -
                            times->sectionsMs - times->graphMs;
    }
    return std::move(world);
}
} // namespace riot::organic
