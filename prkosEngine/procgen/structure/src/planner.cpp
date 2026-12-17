#include "planner.hpp"
#include "prkos/core/localSeed.hpp"
#include "prkos/procgen/structure/sections.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace prkos::organic {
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
    // Joint contacts use an absolute micrometer tolerance in world space.
    return std::hypot(a.x - b.x, a.y - b.y) < 1e-6;
}
} // namespace
void validateGeometry(const Input& input, bool enforceGroupBudget) {
    auto valid = [](WorldPoint path) { return std::abs(path.x) < 1e6 && std::abs(path.y) < 1e6; };
    std::set<Id> ids;
    auto claim = [&](const Id& id) {
        if (id.empty() || !ids.insert(id).second) {
            throw std::invalid_argument("Expected a unique nonempty ID");
        }
    };
    if (enforceGroupBudget &&
        (input.paths.size() > 80 || input.anchors.size() > 80 || input.reservations.size() > 80)) {
        throw std::invalid_argument("Organic group exceeds 80 items");
    }
    for (const auto& path : input.paths) {
        claim(path.id);
        if (path.points.size() < 2 || (enforceGroupBudget && path.points.size() > 256)) {
            throw std::invalid_argument("Invalid tread vertex count");
        }
        double minY = infinity, maxY = -infinity;
        for (size_t i = 0; i < path.points.size(); ++i) {
            const auto point = path.points[i];
            if (!valid(point) || (i && point.x - path.points[i - 1].x < minimumPointSpacingM)) {
                throw std::invalid_argument("Invalid metric tread");
            }
            minY = std::min(minY, point.y);
            maxY = std::max(maxY, point.y);
        }
        if (enforceGroupBudget && (path.points.back().x - path.points.front().x > 100 || maxY - minY > 100)) {
            throw std::invalid_argument("Tread exceeds 100 meters");
        }
    }
    for (const auto& anchor : input.anchors) {
        claim(anchor.id);
        if (anchor.kind != "mount" || !valid(anchor.position)) {
            throw std::invalid_argument("Invalid mounting point");
        }
    }
    for (const auto& socket : input.sockets) {
        claim(socket.root.id);
        if (socket.owner.empty() || socket.root.kind != "mount" || !valid(socket.root.position) ||
            (socket.inward != 1 && socket.inward != -1) || !(socket.dropM >= 0 && socket.dropM <= 6) ||
            std::ranges::find(input.paths, socket.path, &Path::id) == input.paths.end()) {
            throw std::invalid_argument("Invalid grounded face socket");
        }
    }
    for (const auto& reservation : input.reservations) {
        claim(reservation.id);
        const auto bounds = reservation.bounds;
        if (!valid({bounds.left, bounds.top}) || !valid({bounds.right, bounds.bottom}) ||
            bounds.left >= bounds.right || bounds.top >= bounds.bottom) {
            throw std::invalid_argument("Invalid reservation");
        }
    }
}
namespace {
// Wrap both avalanche multiplications at 32 bits, then map the unsigned result into [0,1).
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
    for (const auto& state : states) {
        if (state.chain.empty() || state.chain.back()->position.x < right - 7.6) {
            continue;
        }
        // Preserve the reference comparator's left-to-right subtraction and first-wins tie behavior.
        const auto endPenalty = [right](const State& candidate) {
            return std::abs(candidate.chain.back()->position.x - right) * .06;
        };
        if (!best || state.score + endPenalty(state) - best->score - endPenalty(*best) < 0) {
            best = &state;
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
    bool lateral{};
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
struct Arm {
    double tip, drop, entropy;
    int arch;
};
// Choose the reachable tip on each side of a mount. Adjacent bearings share their midpoint
// unless the selected arch supplies a common crown. Shallow or very short limbs cannot carry a deck.
std::vector<Arm> planArms(const Path& path, const Candidates& chain, size_t index,
                          const std::vector<Arch>& arches, std::uint32_t seed) {
    const auto mount = chain[index];
    const auto foot = mount->position;
    const double left = path.points.front().x, right = path.points.back().x;
    std::vector<Arm> arms;

    for (int side : {-1, 1}) {
        const double extent =
            side < 0 ? (index ? (foot.x + chain[index - 1]->position.x) / 2 : left)
                     : (index + 1 < chain.size() ? (foot.x + chain[index + 1]->position.x) / 2 : right);
        int arch = -1;
        for (size_t j = 0; j < arches.size(); ++j) {
            if ((side < 0 ? arches[j].right : arches[j].left) == mount) {
                arch = static_cast<int>(j);
                break;
            }
        }
        const double reach = (extent - foot.x) * side;
        if (arch < 0 && reach < 1.3) {
            continue;
        }
        const double entropy = noise(seed, {path.id, mount->id, std::int64_t(side)});
        const double inset = right - left < 1 ? 0 : .16;
        const double tip = arch >= 0 ? arches[arch].x
                                     : clampValue(foot.x + side * reach * (.67 + .27 * entropy), left + inset,
                                                  right - inset);
        const double h = foot.y - std::max(profile(path, tip), profile(path, foot.x)) - .43;
        if ((tip - foot.x) * side < .60 || h < .55) {
            continue;
        }
        arms.push_back({tip, std::min({h * .81, 6., .55 + std::abs(tip - foot.x) * (.50 + .33 * entropy)}),
                        entropy, arch});
    }
    return arms;
}
class StructuralPlanner {
public:
    explicit StructuralPlanner(Timings* timings) : times(timings) {}
    Structure plan(const Input& input);

private:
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
                const auto mount = chain[i - 1], bearing = chain[i];
                const double gap = bearing->position.x - mount->position.x;
                if (gap >= 5 && mount->position.x >= left && bearing->position.x <= right &&
                    !omittedArches.contains(mountId(mount->id, bearing->id))) {
                    const double variation = noise(world.seed, {path.id, mount->id, bearing->id, u"crown"});
                    const double crownX = mount->position.x + gap * (.41 + .18 * variation);
                    plan.arches.push_back({mount, bearing, crownX});
                }
            }
            for (size_t i = 0; i < chain.size(); ++i) {
                const auto mount = chain[i];
                const auto foot = mount->position;
                const auto arms = planArms(path, chain, i, plan.arches, world.seed);
                // Paired shoulders share one neck height, but an arch rejected by either foot must be
                // retried.
                const double neck = arms.size() == 2
                                        ? std::min({.95, (foot.y - profile(path, foot.x) - .285) * .16,
                                                    arms[0].drop * .32, arms[1].drop * .32})
                                        : 0;
                Bearing bearing{mount, {}, false, infinity};
                for (auto arm : arms) {
                    Part part;
                    {
                        Measurement elapsed(times ? &times->sectionsMs : nullptr);
                        part = shoulder(path, *mount, arm.tip, arm.drop, arm.arch >= 0, arm.entropy, neck);
                    }
                    const bool reserved = blocked(part.outline, boxes);
                    if (reserved || std::any_of(part.outline.begin(), part.outline.end(),
                                                [&](auto q) { return q.y >= foot.y; })) {
                        if (arm.arch >= 0) {
                            const auto arch = plan.arches[arm.arch];
                            omittedArches.insert(mountId(arch.left->id, arch.right->id));
                            retryArches = true;
                        }
                        invalid.insert(mount);
                        reason = reserved ? "reserved-support" : "shallow";
                        break;
                    }
                    bearing.top = std::min(bearing.top, *part.neckY + .07);
                    bearing.targets.push_back({std::move(part), arm.arch});
                }
                const bool inner = foot.x >= left && foot.x <= right;
                if (bearing.targets.empty() && !inner) {
                    invalid.insert(mount);
                    continue;
                }
                bearing.direct = bearing.targets.empty() || (inner && bearing.targets.size() == 1);
                if (bearing.direct) {
                    bearing.top = std::min(bearing.top, profile(path, foot.x) + .24);
                }
                const auto existing = findStation(mount);
                const double higher = std::min(bearing.top, existing ? existing->top : infinity);
                bool obstructed = higher >= foot.y;
                if (!obstructed) {
                    Part trunk;
                    {
                        Measurement elapsed(times ? &times->sectionsMs : nullptr);
                        trunk = column(*mount, higher);
                    }
                    obstructed = blocked(trunk.outline, boxes);
                }
                if (obstructed) {
                    invalid.insert(mount);
                    reason = "reserved-support";
                    continue;
                }
                plan.mounts.push_back(std::move(bearing));
            }
            // A blocked crown gets one retry as separate arms. Otherwise discard only failed
            // anchors and re-run the span search before publishing any geometry for this path.
            if (retryArches) {
                continue;
            }
            if (!invalid.empty()) {
                std::erase_if(options, [&](auto mount) { return invalid.contains(mount); });
                continue;
            }
            // Check the actual contact coordinates after branch reach and arch sharing.
            // An overhang above 6.7 m or a contact gap above 16.5 m leaves the authored route unresolved.
            std::vector<double> seats;
            for (const auto& bearing : plan.mounts) {
                for (const auto& target : bearing.targets) {
                    seats.push_back(target.part.guide.back().x);
                }
                if (bearing.direct) {
                    seats.push_back(bearing.anchor->position.x);
                }
            }
            std::sort(seats.begin(), seats.end());
            if (seats.empty() || seats.front() - left > 6.7 || right - seats.back() > 6.7 ||
                std::adjacent_find(seats.begin(), seats.end(), [](double mount, double bearing) {
                    return bearing - mount > 16.5;
                }) != seats.end()) {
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
        const auto& source = world.graph.nodes[from];
        auto& destination = world.graph.nodes[to];
        Id tag(kind.begin(), kind.end());
        world.graph.edges.push_back({compositeId({tag, source.id, destination.id}), kind, source.id,
                                     destination.id, std::move(points)});
        ++destination.required;
    }
    size_t joint(const Mount* mount, WorldPoint point, const Id& pathId, const Id& role) {
        auto* station = findStation(mount);
        if (!station) {
            stations.push_back({mount, mount->position.y, {}});
            station = &stations.back();
        }
        station->top = std::min(station->top, point.y);
        for (auto index : station->joints) {
            if (touches(world.graph.nodes[index].position, point)) {
                return index;
            }
        }
        auto index = node(compositeId({u"fork", mount->id, pathId, role}), "junction", point);
        station->joints.push_back(index);
        return index;
    }
    // Surveyed side faces can carry short decks alone. A long span requires an opposite
    // wall or one grounded column near its far end. Never publish a partial bearing chain.
    std::optional<Plan> lateralPlan(const Path& path, const Input& input, const Candidates& columns) {
        const double left = path.points.front().x, right = path.points.back().x, width = right - left;
        Plan result;
        for (int direction : {1, -1}) {
            for (const auto& socket : input.sockets) {
                if (socket.path != path.id || socket.inward != direction) {
                    continue;
                }
                const auto& mount = socket.root;
                Bearing bearing{&mount, {}, socket.dropM == 0, mount.position.y, true};
                if (!bearing.direct) {
                    const double reach = std::min(4.2, width * .70);
                    const double tip = std::clamp(mount.position.x + direction * reach, left, right);
                    if (std::abs(tip - mount.position.x) < .6) {
                        continue;
                    }
                    auto arm = shoulder(path, mount, tip, socket.dropM, false,
                                        noise(world.seed, {path.id, mount.id}), 0, true);
                    if (!touches(arm.guide.front(), mount.position) || blocked(arm.outline, boxes)) {
                        continue;
                    }
                    bearing.targets.push_back({std::move(arm), -1});
                }
                result.mounts.push_back(std::move(bearing));
                break;
            }
        }
        if (result.mounts.empty() || width > 16.5) {
            return {};
        }
        if (result.mounts.size() == 1 && width > 6.) {
            const double far = result.mounts.front().anchor->position.x < (left + right) * .5 ? right : left;
            const Mount* best = nullptr;
            for (const auto* columnRoot : columns) {
                const auto p = columnRoot->position;
                if (p.x < left || p.x > right || std::abs(p.x - far) > 3.5 ||
                    (best && std::abs(best->position.x - far) <= std::abs(p.x - far))) {
                    continue;
                }
                if (!blocked(column(*columnRoot, profile(path, p.x) + .24).outline, boxes)) {
                    best = columnRoot;
                }
            }
            if (!best) {
                return {};
            }
            result.mounts.push_back({best, {}, true, profile(path, best->position.x) + .24});
        }
        return result;
    }
    void commit(const Path& path, Plan& plan, Part beam) {
        Measurement elapsed(times ? &times->graphMs : nullptr);
        std::vector<size_t> contacts;
        std::map<int, size_t> crowns;
        Decision decision{path.id, {}, {}, static_cast<int>(plan.arches.size())};
        // Publish mount proposal only after all its bearings clear reservations. Both arch legs share one
        // seat.
        for (auto& bearing : plan.mounts) {
            const auto mount = bearing.anchor;
            used.insert(mount->id);
            decision.anchors.push_back(mount->id);
            std::optional<size_t> socketRoot;
            if (bearing.lateral) {
                socketRoot = node(compositeId({u"root", mount->id}), "anchor", mount->position);
                world.graph.nodes[*socketRoot].anchorId = mount->id;
            }
            if (bearing.direct && socketRoot) {
                contacts.push_back(*socketRoot);
            } else if (bearing.direct) {
                contacts.push_back(joint(mount, {mount->position.x, profile(path, mount->position.x) + .24},
                                         path.id, u"bearing"));
            }
            for (auto& targetArm : bearing.targets) {
                auto& part = targetArm.part;
                size_t seat;
                if (targetArm.arch >= 0 && crowns.contains(targetArm.arch)) {
                    seat = crowns.at(targetArm.arch);
                } else {
                    seat =
                        node(compositeId({u"seat", path.id, mount->id, part.id}), "seat", part.guide.back());
                    contacts.push_back(seat);
                    if (targetArm.arch >= 0) {
                        crowns[targetArm.arch] = seat;
                    }
                }
                const auto fork =
                    socketRoot ? *socketRoot : joint(mount, part.guide.front(), path.id, part.id);
                edge(part.kind, fork, seat, Ring(part.guide.begin(), part.guide.end()));
                world.parts.push_back(std::move(part));
                ++decision.branches;
            }
            if (!bearing.lateral) {
                auto* station = findStation(mount);
                station->top = std::min(station->top, bearing.top);
            }
        }
        // The load path follows every intermediate authored bend on its way to platform center.
        const double center = (path.points.front().x + path.points.back().x) / 2;
        auto target =
            node(compositeId({u"platform", path.id}), "platform", {center, profile(path, center) + .24});
        for (auto index : contacts) {
            auto origin = world.graph.nodes[index].position;
            Ring points;
            for (auto vertex : path.points) {
                if (vertex.x > std::min(origin.x, center) && vertex.x < std::max(origin.x, center)) {
                    points.push_back({vertex.x, vertex.y + .24});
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
    for (const auto& node : graph.nodes) {
        nodes[node.id] = &node;
    }
    for (const auto& source : anchors) {
        roots[source.id] = &source;
    }
    for (const auto& edge : graph.edges) {
        if (!nodes.contains(edge.from) || !nodes.contains(edge.to)) {
            invalid.push_back(edge.id);
        }
        incoming[edge.to].push_back(&edge);
    }
    // A seat depending on two feet is rooted only when every required incoming limb physically meets it.
    std::function<bool(const Node&)> rooted = [&](const Node& node) {
        if (good.contains(node.id)) {
            return true;
        }
        if (!visiting.insert(node.id).second) {
            return false;
        }
        const auto& edges = incoming[node.id];
        bool valid = false;
        if (node.kind == "anchor") {
            auto root = roots.find(node.anchorId);
            valid = edges.empty() && root != roots.end() && root->second->kind == "mount" &&
                    touches(node.position, root->second->position);
        } else {
            valid = !edges.empty() && static_cast<int>(edges.size()) == node.required;
            for (auto edge : edges) {
                auto source = nodes.find(edge->from);
                if (!valid || edge->points.size() < 2 || source == nodes.end() ||
                    !touches(edge->points.front(), source->second->position) ||
                    !touches(edge->points.back(), node.position) || !rooted(*source->second)) {
                    valid = false;
                    break;
                }
            }
        }
        visiting.erase(node.id);
        if (valid) {
            good.insert(node.id);
        }
        return valid;
    };
    for (const auto& node : graph.nodes) {
        if (!rooted(node)) {
            invalid.push_back(node.id);
        }
    }
    return invalid;
}
Structure StructuralPlanner::plan(const Input& input) {
    Clock::time_point start;
    if (times) {
        *times = {};
        start = Clock::now();
    }
    validateGeometry(input);
    world.seed = input.seed;
    world.gameplay = input.paths;
    for (const auto& reservation : input.reservations) {
        boxes.push_back(reservation.bounds);
    }
    // Build bottom-up so upper decks can reuse established bearings. UTF-16 ID order breaks ties.
    auto lowest = [](const Path& path) {
        double y = -infinity;
        for (auto vertex : path.points) {
            y = std::max(y, vertex.y);
        }
        return y;
    };
    std::sort(world.gameplay.begin(), world.gameplay.end(), [&](const Path& first, const Path& second) {
        return lowest(first) == lowest(second) ? first.id < second.id : lowest(first) > lowest(second);
    });
    for (const auto& path : world.gameplay) {
        Part beam;
        {
            Measurement elapsed(times ? &times->sectionsMs : nullptr);
            beam = girder(path);
        }
        std::string reason = "reserved-deck";
        if (!blocked(beam.outline, boxes)) {
            Candidates options;
            for (const auto& anchor : input.anchors) {
                const auto point = anchor.position;
                const double height = point.y - profile(path, point.x);
                if (point.x >= path.points.front().x - 5 && point.x <= path.points.back().x + 5 &&
                    height > 1.05 && height < 64) {
                    options.push_back(&anchor);
                }
            }
            reason = options.empty() ? "no-anchor" : "span";
            auto plan = lateralPlan(path, input, options);
            if (!plan) {
                plan = propose(path, std::move(options), reason);
            }
            if (plan) {
                commit(path, *plan, std::move(beam));
                continue;
            }
        }
        world.decisions.push_back({path.id, reason, {}});
    }
    // Connect every column from its physical root upward through all committed floor joints.
    for (auto& station : stations) {
        const auto anchor = station.anchor;
        {
            Measurement elapsed(times ? &times->sectionsMs : nullptr);
            world.parts.push_back(column(*anchor, station.top));
        }
        Measurement elapsed(times ? &times->graphMs : nullptr);
        auto last = node(compositeId({u"root", anchor->id}), "anchor", anchor->position);
        world.graph.nodes[last].anchorId = anchor->id;
        std::sort(station.joints.begin(), station.joints.end(), [&](size_t i, size_t j) {
            const auto& nodeData = world.graph.nodes[i];
            const auto& other = world.graph.nodes[j];
            return nodeData.position.y == other.position.y ? nodeData.id < other.id
                                                           : nodeData.position.y > other.position.y;
        });
        for (auto joint : station.joints) {
            edge("column", last, joint,
                 {world.graph.nodes[last].position, world.graph.nodes[joint].position});
            last = joint;
        }
    }
    // Protect metal around actual joints after all floors have contributed their contacts.
    std::vector<Bounds> joints;
    for (const auto& nodeData : world.graph.nodes) {
        if (nodeData.kind == "junction" || nodeData.kind == "seat") {
            auto point = nodeData.position;
            joints.push_back({point.x - .16, point.x + .16, point.y - .16, point.y + .16});
        }
    }
    for (auto& part : world.parts) {
        std::erase_if(part.holes, [&](const Ring& ring) { return blocked(ring, joints); });
    }
    {
        Measurement elapsed(times ? &times->graphMs : nullptr);
        auto roots = input.anchors;
        for (const auto& socket : input.sockets) {
            roots.push_back(socket.root);
        }
        if (!invalidSupports(world.graph, roots).empty()) {
            throw std::logic_error("Broken support chain");
        }
    }
    if (times) {
        times->planningMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count() -
                            times->sectionsMs - times->graphMs;
    }
    return std::move(world);
}
Structure planStructure(const Input& input, Timings* times) {
    return StructuralPlanner(times).plan(input);
}
} // namespace prkos::organic
