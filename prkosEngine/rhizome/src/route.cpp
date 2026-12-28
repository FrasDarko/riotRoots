#include "prkos/rhizome/route.hpp"
#include "gate.hpp"
#include "meshDistance.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>

namespace prkos::rhizome {
using detail::besideGate;
using detail::sideOf;
namespace {
constexpr double far = std::numeric_limits<double>::infinity();
/// What can not be seen from a place is reached round something: so much longer than straight.
constexpr double hiddenShare = 1.5;
/// Of two gates about as good, the one further along: what lies on the way to a gate counts a little more.
constexpr double onTheWay = 1.02;
/// A gate that was aimed at stays so until another is this much better, metres.
constexpr double keepM = .05;
/// This near a border its own direction takes over from that of the point on it, metres.
constexpr double overM = .1;
/// This near a gate beside a corner one is at it, and aims at what can be seen from there, metres.
constexpr double atCornerM = .03;
/// So far short of a goal it does not matter what closes the way to it, metres.
constexpr double edgeM = .01;

Vec2 wide(const std::array<float, 2>& v) {
    return {v[0], v[1]};
}
Vec3 within(Vec3 d, Vec3 normal) {
    d = d - normal * math::dot(d, normal);
    const double l = math::length(d);
    return l > 1e-9 ? d * (1 / l) : Vec3{};
}
/// The middle of where two things touch, on one of them.
SurfaceRef placeOf(const Surfaces& surfaces, const Contact& contact, int side) {
    const auto instance = side == 0 ? contact.a : contact.b;
    const auto border = side == 0 ? contact.borderA : contact.borderB;
    const auto& shape = surfaces.shape(instance);
    SurfaceRef at{instance, shape.borders[border].patch, 0, {}};
    placeOn(shape, border,
            side == 0 ? (contact.fromA + contact.toA) / 2. : (contact.fromB + contact.toB) / 2., at.cursor,
            at.uv);
    return at;
}
/// About how long the way between two places of a patch is; longer where something lies between them.
double lengthOn(const Shape& shape, const SurfaceRef& a, const SurfaceRef& b) {
    const double length = lengthBetween(shape, a.patch, a.cursor, a.uv, b.cursor, b.uv);
    return clearWay(shape, a.patch, a.uv, b.uv) ? length : length * hiddenShare;
}
/// From a place of a patch to another in its `uv`, the shorter way round what closes round itself.
Vec2 between(const Shape& shape, std::uint32_t patchIndex, Vec2 from, Vec2 to) {
    auto d = to - from;
    const auto& patch = shape.patches[patchIndex];
    if (patch.kind == PatchKind::Sweep) {
        const auto& sweep = shape.sweeps[patch.data];
        if (sweep.ring) {
            d.x -= sweep.steps() * std::round(d.x / sweep.steps());
        }
        if (sweep.tube) {
            d.y -= sweep.lanes() * std::round(d.y / sweep.lanes());
        }
    }
    return d;
}
/// Whether nothing lies between a place and the goal, `length` metres apart: the goal itself may lie on an
/// edge.
bool sees(const Shape& shape, std::uint32_t patch, Vec2 from, Vec2 goal, double length) {
    const auto d = between(shape, patch, from, goal);
    return length <= edgeM || clearWay(shape, patch, from, from + d * (1 - edgeM / length));
}
/// The direction from a place of a patch to another as `uv` says it, in space.
Vec3 towards(const Shape& shape, const SurfaceRef& at, const Evaluation& here, Vec2 uv) {
    const auto d = between(shape, at.patch, at.uv, uv);
    return here.du * d.x + here.dv * d.y;
}
/// The way out over an edge of a patch, at the place `here`.
Vec3 outOver(const Shape& shape, const Border& border, const Evaluation& here) {
    const auto e = cornerOf(shape, border, true) - cornerOf(shape, border, false);
    return within(math::cross(e, here.normal), here.normal); // the patch lies on the left
}
} // namespace

Route::Route() : wave_(std::make_unique<detail::MeshDistance>()) {}
Route::~Route() = default;
Route::Route(Route&&) noexcept = default;
Route& Route::operator=(Route&&) noexcept = default;

Route::Node Route::nodeOf(Instance instance, std::uint32_t gate, int side) const {
    return base_[instance.index] + 2 * gate + std::uint32_t(side);
}

std::uint32_t Route::slotOf(Node node) const {
    std::uint32_t index = 0;
    for (std::uint32_t k = 0; k < base_.size(); ++k) {
        if (base_[k] != none && base_[k] <= node) {
            index = k;
        }
    }
    return index;
}

double Route::tollAt(const Surfaces& surfaces, Instance instance, std::uint32_t gate, int side) const {
    if (!appeal_) {
        return 1;
    }
    const auto& shape = surfaces.shape(instance);
    const auto patch = shape.borders[shape.gates[gate].border[side]].patch;
    return shape.patches[patch].kind == PatchKind::Mesh
               ? 1
               : 1 + mostToll * affinity_ * (1 - appeal_->beside(instance, gate, side));
}
double Route::tollAt(const Surfaces& surfaces, const SurfaceRef& at, const Evaluation& here) const {
    return !appeal_ || surfaces.shape(at.instance).patches[at.patch].kind == PatchKind::Mesh
               ? 1
               : 1 + mostToll * affinity_ * (1 - appeal_->at(surfaces, at, here).worth);
}

void Route::clear() {
    goal_ = {};
    appeal_ = nullptr;
    affinity_ = 0;
    base_.clear();
    owners_.clear();
    contacts_.clear();
    distance_.clear();
    length_.clear();
    next_.clear();
    field_.patch = none;
}

void Route::find(const Surfaces& surfaces, const SurfaceRef& goal, std::span<const Stop> without,
                 const Appeal* appeal, double affinity) {
    clear();
    goal_ = goal;
    appeal_ = affinity > 0 ? appeal : nullptr;
    affinity_ = affinity;
    topology_ = surfaces.topology();
    if (!surfaces.valid(goal.instance) || goal.patch >= surfaces.shape(goal.instance).patches.size()) {
        return;
    }
    std::uint32_t nodes = 0;
    std::size_t corners = 0, triangles = 0;
    for (const auto instance : surfaces.instances()) {
        if (instance.index >= base_.size()) {
            base_.resize(instance.index + 1, none);
            owners_.resize(instance.index + 1);
        }
        const auto& shape = surfaces.shape(instance);
        base_[instance.index] = nodes;
        owners_[instance.index] = instance;
        nodes += 2 * std::uint32_t(shape.gates.size());
        for (const auto& mesh : shape.meshes) {
            corners = std::max(corners, std::size_t(mesh.vertices));
            triangles = std::max(triangles, std::size_t(mesh.triangles));
        }
    }
    contactBase_ = nodes;
    for (const auto& contact : surfaces.contacts()) {
        if (contact.touching) {
            contacts_.push_back(contact);
            nodes += 2;
        }
    }
    distance_.assign(nodes, far);
    length_.assign(appeal_ ? nodes : 0, far);
    next_.assign(nodes, none);
    // Room for the largest joint now, so that nothing is allocated on the way.
    wave_->reserve(corners, triangles);

    using Entry = std::pair<double, Node>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
    const auto barred = [&](Node node) {
        return std::ranges::any_of(without, [&](const Stop& stop) {
            return surfaces.valid(stop.instance) && node - nodeOf(stop.instance, stop.gate, 0) < 2;
        });
    };
    // `length` is of the way from here to `next`, which costs `distance` in all.
    const auto reach = [&](Node node, double distance, Node next, double length) {
        if (distance < distance_[node] && !barred(node)) {
            distance_[node] = distance;
            next_[node] = next;
            if (appeal_) {
                length_[node] = length + (next == toGoal ? 0 : length_[next]);
            }
            open.emplace(distance, node);
        }
    };
    // Round a joint is longer than through it: from a goal in one the distance goes over its triangles.
    const auto& home = surfaces.shape(goal.instance);
    const bool inJoint = home.patches[goal.patch].kind == PatchKind::Mesh;
    if (inJoint) {
        const auto& mesh = home.meshes[home.patches[goal.patch].data];
        const auto here = evaluate(home, goal.patch, goal.cursor, goal.uv);
        wave_->begin(home, mesh);
        for (const auto c : home.triangles[mesh.triangle + goal.cursor].corner) {
            wave_->reach(c, math::length(home.vertices[c].wide() - here.at));
        }
        wave_->run();
    }
    // Everything one can come from, on the patch of `at`, to a place that is `distance` from the goal.
    const auto around = [&](const SurfaceRef& at, double distance, Node next) {
        const auto& shape = surfaces.shape(at.instance);
        const auto& patch = shape.patches[at.patch];
        const double here = toll(surfaces, at);
        for (std::uint32_t k = 0; k < patch.gates; ++k) {
            const auto g = shape.patchGates[patch.gate + k];
            const int side = sideOf(shape, shape.gates[g], at.patch);
            const auto beside = besideGate(shape, at.instance, shape.gates[g], side);
            double length{};
            if (inJoint && next == toGoal) {
                const auto& mesh = shape.meshes[patch.data];
                const auto& corner = shape.triangles[mesh.triangle + beside.cursor].corner;
                const std::array<double, 3> weight{1 - beside.uv.x - beside.uv.y, beside.uv.x, beside.uv.y};
                for (std::size_t c = 0; c < 3; ++c) {
                    length += weight[c] > 1e-9 ? weight[c] * wave_->value[corner[c] - mesh.vertex] : 0;
                }
            } else if (next == toGoal) {
                length = lengthBetween(shape, at.patch, beside.cursor, beside.uv, at.cursor, at.uv);
                if (!sees(shape, at.patch, beside.uv, at.uv, length)) {
                    continue; // the way round what hides it leads from gate to gate; none: it parts the patch
                }
            } else {
                length = lengthOn(shape, beside, at);
            }
            reach(nodeOf(at.instance, g, side),
                  distance + length * ((here + tollAt(surfaces, at.instance, g, side)) / 2), next, length);
        }
        for (std::uint32_t c = 0; c < contacts_.size(); ++c) {
            for (int side = 0; side < 2; ++side) {
                const auto place = placeOf(surfaces, contacts_[c], side);
                if (place.instance == at.instance && place.patch == at.patch && !(place == at)) {
                    const double length = lengthOn(shape, place, at);
                    reach(contactBase_ + 2 * c + std::uint32_t(side),
                          distance + length * ((here + toll(surfaces, place)) / 2), next, length);
                }
            }
        }
    };
    around(goal, 0, toGoal);
    while (!open.empty()) {
        const auto [distance, node] = open.top();
        open.pop();
        if (distance > distance_[node]) {
            continue;
        }
        if (node >= contactBase_) {
            const auto c = (node - contactBase_) / 2;
            const int side = int((node - contactBase_) % 2);
            reach(contactBase_ + 2 * c + std::uint32_t(1 - side), distance + crossingM, node, crossingM);
            around(placeOf(surfaces, contacts_[c], side), distance, node);
            continue;
        }
        const auto index = slotOf(node);
        const auto instance = owners_[index];
        const auto& shape = surfaces.shape(instance);
        const auto g = (node - base_[index]) / 2;
        const int side = int((node - base_[index]) % 2);
        const auto& gate = shape.gates[g];
        if (gate.portal != none && surfaces.isOpen(instance, gate.portal)) {
            reach(nodeOf(instance, g, 1 - side),
                  distance + crossingM + gate.insideM[0] * tollAt(surfaces, instance, g, 0) +
                      gate.insideM[1] * tollAt(surfaces, instance, g, 1),
                  node, crossingM + gate.insideM[0] + gate.insideM[1]);
        }
        const auto patch = shape.borders[gate.border[side]].patch;
        const double near = tollAt(surfaces, instance, g, side);
        for (auto w = shape.firstWay[g]; w < shape.firstWay[g + 1]; ++w) {
            const auto& way = shape.ways[w];
            if (way.patch == patch) {
                const int there = sideOf(shape, shape.gates[way.to], patch);
                reach(nodeOf(instance, way.to, there),
                      distance + way.lengthM * ((near + tollAt(surfaces, instance, way.to, there)) / 2), node,
                      way.lengthM);
            }
        }
        for (std::uint32_t c = 0; c < contacts_.size(); ++c) {
            for (int s = 0; s < 2; ++s) {
                const auto place = placeOf(surfaces, contacts_[c], s);
                if (place.instance == instance && place.patch == patch) {
                    const double length = lengthOn(shape, place, besideGate(shape, instance, gate, side));
                    reach(contactBase_ + 2 * c + std::uint32_t(s),
                          distance + length * ((near + toll(surfaces, place)) / 2), node, length);
                }
            }
        }
    }
}

bool Route::comesBack(const Surfaces& surfaces, Node node, Instance instance, std::uint32_t patch) const {
    for (; node < toGoal; node = next_[node]) {
        Instance on;
        std::uint32_t border{};
        if (node < contactBase_) {
            const auto index = slotOf(node);
            on = owners_[index];
            border = surfaces.shape(on).gates[(node - base_[index]) / 2].border[(node - base_[index]) % 2];
        } else {
            const auto& contact = contacts_[(node - contactBase_) / 2];
            const bool first = (node - contactBase_) % 2 == 0;
            on = first ? contact.a : contact.b;
            border = first ? contact.borderA : contact.borderB;
        }
        if (on == instance && surfaces.shape(on).borders[border].patch == patch) {
            return true;
        }
    }
    return node == toGoal && goal_.instance == instance && goal_.patch == patch;
}

double Route::beside(const Surfaces& surfaces, const SurfaceRef& at, std::uint32_t from,
                     std::uint32_t portal) const {
    const auto& shape = surfaces.shape(at.instance);
    const auto& patch = shape.patches[at.patch];
    const auto here = evaluate(shape, at.patch, at.cursor, at.uv).at;
    double best = far;
    if (goal_.instance == at.instance && goal_.patch == at.patch) {
        const double length =
            lengthBetween(shape, at.patch, at.cursor, at.uv, goal_.cursor, goal_.uv) * toll(surfaces, goal_);
        best = clearWay(shape, at.patch, at.uv, goal_.uv) ? length : length * 2 * hiddenShare;
    }
    for (std::uint32_t k = 0; k < patch.gates; ++k) {
        const auto g = shape.patchGates[patch.gate + k];
        const auto& gate = shape.gates[g];
        // On something large only those near by: there are enough of them.
        if (patch.gates > 32 && gate.portal != portal) {
            continue;
        }
        const int side = sideOf(shape, gate, at.patch);
        const auto node = nodeOf(at.instance, g, side);
        if (!(distance_[node] + math::length(gate.at.wide() - here) - gate.insideM[side] < best)) {
            continue;
        }
        const auto place = besideGate(shape, at.instance, gate, side);
        const double total =
            distance_[node] + lengthBetween(shape, at.patch, at.cursor, at.uv, place.cursor, place.uv) *
                                  tollAt(surfaces, at.instance, g, side);
        // Not where the way from there leads back.
        if (total < best && !comesBack(surfaces, node, at.instance, from)) {
            best = total;
        }
    }
    return best;
}

void Route::measure(const Surfaces& surfaces, Instance instance, std::uint32_t patchIndex,
                    std::size_t corners) const {
    const auto& shape = surfaces.shape(instance);
    const auto& patch = shape.patches[patchIndex];
    const auto& mesh = shape.meshes[patch.data];
    auto& wave = *wave_;
    if (!(field_.instance == instance) || field_.patch != patchIndex) {
        field_ = {instance, patchIndex, 0, false};
        wave.begin(shape, mesh);
    }
    // It comes in over the borders one may leave by, and from the goal if that is here.
    constexpr std::size_t aBorder = 20;
    while (field_.borders < patch.borders && corners > 0) {
        const auto b = patch.border + field_.borders++;
        const auto& border = shape.borders[b];
        corners -= std::min(corners, aBorder);
        if (border.twin == none || !surfaces.isOpen(instance, border.portal)) {
            continue;
        }
        SurfaceRef beyond{instance, shape.borders[border.twin].patch, 0, {}};
        placeOn(shape, border.twin, 1, beyond.cursor, beyond.uv);
        const double distance = beside(surfaces, beyond, patchIndex, border.portal);
        if (distance < far) {
            const auto& corner = shape.triangles[mesh.triangle + std::uint32_t(border.a[0])].corner;
            wave.reach(corner[std::size_t(border.a[1])], distance + crossingM);
        }
    }
    if (field_.borders < patch.borders) {
        return;
    }
    if (!field_.begun) {
        field_.begun = true;
        for (std::uint32_t c = 0; c < contacts_.size(); ++c) {
            for (int side = 0; side < 2; ++side) {
                const auto& contact = contacts_[c];
                const auto owner = side == 0 ? contact.a : contact.b;
                const auto border = side == 0 ? contact.borderA : contact.borderB;
                const auto other = contactBase_ + 2 * c + std::uint32_t(1 - side);
                if (!(owner == instance) || shape.borders[border].patch != patchIndex ||
                    comesBack(surfaces, other, instance, patchIndex)) {
                    continue;
                }
                const auto& edge = shape.borders[border];
                const auto& corner = shape.triangles[mesh.triangle + std::uint32_t(edge.a[0])].corner;
                wave.reach(corner[std::size_t(edge.a[1])], distance_[other] + crossingM);
                wave.reach(corner[(std::size_t(edge.a[1]) + 1) % 3], distance_[other] + crossingM);
            }
        }
        if (goal_.instance == instance && goal_.patch == patchIndex) {
            const auto here = evaluate(shape, patchIndex, goal_.cursor, goal_.uv);
            for (const auto c : shape.triangles[mesh.triangle + goal_.cursor].corner) {
                wave.reach(c, math::length(shape.vertices[c].wide() - here.at));
            }
        }
    }
    wave.run(corners);
}
void Route::prepare(const Surfaces& surfaces, const SurfaceRef& at, std::uint32_t gate,
                    std::size_t corners) const {
    const auto& shape = surfaces.shape(at.instance);
    if (empty() || gate >= shape.gates.size() || shape.patches[at.patch].kind == PatchKind::Mesh) {
        return;
    }
    const auto& ahead = shape.gates[gate];
    const auto next = shape.borders[ahead.border[1 - sideOf(shape, ahead, at.patch)]].patch;
    if (shape.patches[next].kind != PatchKind::Mesh) {
        return;
    }
    measure(surfaces, at.instance, next, corners);
}

bool Route::meshStep(const Surfaces& surfaces, const SurfaceRef& at, Step& out) const {
    const auto& shape = surfaces.shape(at.instance);
    const auto& mesh = shape.meshes[shape.patches[at.patch].data];
    const auto& corner = shape.triangles[mesh.triangle + at.cursor].corner;
    std::array<double, 3> value{};
    for (std::size_t k = 0; k < 3; ++k) {
        value[k] = wave_->value[corner[k] - mesh.vertex];
        if (!(value[k] < far)) {
            return false;
        }
    }
    const auto here = evaluate(shape, at.patch, at.cursor, at.uv);
    const double u = value[1] - value[0], v = value[2] - value[0];
    const double uu = math::dot(here.du, here.du), uv = math::dot(here.du, here.dv),
                 vv = math::dot(here.dv, here.dv), det = std::max(uu * vv - uv * uv, 1e-18);
    // The wave counts what lies behind the joint as it costs; its length has the same share of that as
    // before.
    const double share = out.costM > 0 ? out.distanceM / out.costM : 1;
    out.costM = value[0] + u * at.uv.x + v * at.uv.y;
    out.distanceM = appeal_ ? out.costM * share : out.costM;
    out.direction =
        within(here.du * -((u * vv - v * uv) / det) + here.dv * -((v * uu - u * uv) / det), here.normal);
    return math::dot(out.direction, out.direction) > .5;
}

Route::Step Route::from(const Surfaces& surfaces, const SurfaceRef& at, std::uint32_t keep,
                        Node& first) const {
    Step out;
    first = none;
    if (empty() || !surfaces.valid(at.instance) || at.instance.index >= base_.size() ||
        !(owners_[at.instance.index] == at.instance)) {
        return out;
    }
    const auto& shape = surfaces.shape(at.instance);
    const auto& patch = shape.patches[at.patch];
    const auto here = evaluate(shape, at.patch, at.cursor, at.uv);
    if (!here.valid) {
        return out;
    }
    const double near = tollAt(surfaces, at, here);
    // The goal itself, a gate, or a contact: the least of the way there and on from there.
    double best = far, kept = far;
    Node chosen = none;
    double aim = 0;
    // What something hides counts only where no gate can be seen at all: how long the way round it is no one
    // knows, or whether there is one.
    double guess = far, guessAim = 0;
    Node guessed = none;
    const bool same = goal_.instance == at.instance && goal_.patch == at.patch;
    if (same) {
        const double length = lengthBetween(shape, at.patch, at.cursor, at.uv, goal_.cursor, goal_.uv);
        const bool clear = sees(shape, at.patch, at.uv, goal_.uv, length);
        const double cost = appeal_ ? length * ((near + toll(surfaces, goal_)) / 2) : length;
        (clear ? best : guess) = clear ? cost : cost * 2 * hiddenShare;
        (clear ? aim : guessAim) = length;
        (clear ? chosen : guessed) = toGoal;
    }
    double keptAim = 0;
    Node keptNode = none;
    const auto look = [&](std::uint32_t g) {
        const auto& gate = shape.gates[g];
        const int side = sideOf(shape, gate, at.patch);
        const auto node = nodeOf(at.instance, g, side);
        if (!(distance_[node] < far)) {
            return;
        }
        // A bound first: no way is shorter than straight through space.
        if (g != keep && math::length(gate.at.wide() - here.at) - .5 + distance_[node] > best) {
            return;
        }
        const auto beside = besideGate(shape, at.instance, gate, side);
        double length = lengthBetween(shape, at.patch, at.cursor, at.uv, beside.cursor, beside.uv);
        if (const double in = gate.insideM[side];
            in > 0 && length < 3 * in && next_[node] == nodeOf(at.instance, g, 1 - side)) {
            // Between that place and the border, or beside it: straight over.
            length = std::min(length, math::length(gate.at.wide() - here.at) - in);
        }
        const double cost = length * ((near + tollAt(surfaces, at.instance, g, side)) / 2);
        const double total = cost * onTheWay + distance_[node];
        if (total >= best && g != keep) {
            return;
        }
        if (!clearWay(shape, at.patch, at.uv, beside.uv)) {
            if (const double round = cost * hiddenShare + distance_[node] + .5; round < guess) {
                guess = round;
                guessed = node;
                guessAim = length;
            }
            return;
        }
        if (g == keep) {
            kept = total;
            keptNode = node;
            keptAim = length;
        }
        if (total < best) {
            best = total;
            chosen = node;
            aim = length;
        }
    };
    if (keep != none && (sideOf(shape, shape.gates[keep], at.patch) == 0 ||
                         shape.borders[shape.gates[keep].border[1]].patch == at.patch)) {
        look(keep); // most likely the best: then few others are looked at
    }
    for (std::uint32_t k = 0; k < patch.gates; ++k) {
        if (const auto g = shape.patchGates[patch.gate + k]; g != keep) {
            look(g);
        }
    }
    for (std::uint32_t c = 0; c < contacts_.size(); ++c) {
        for (int side = 0; side < 2; ++side) {
            const auto& contact = contacts_[c];
            const auto border = side == 0 ? contact.borderA : contact.borderB;
            if (!((side == 0 ? contact.a : contact.b) == at.instance) ||
                shape.borders[border].patch != at.patch) {
                continue;
            }
            SurfaceRef beside{at.instance, at.patch, 0, {}};
            placeOn(shape, border,
                    side == 0 ? (contact.fromA + contact.toA) / 2. : (contact.fromB + contact.toB) / 2.,
                    beside.cursor, beside.uv);
            const auto node = contactBase_ + 2 * c + std::uint32_t(side);
            const double length = lengthOn(shape, at, beside);
            const double cost = appeal_ ? length * ((near + toll(surfaces, beside)) / 2) : length;
            if (cost + distance_[node] < best) {
                best = cost + distance_[node];
                chosen = node;
                aim = length;
            }
        }
    }
    if (chosen == none) {
        const auto seen = [&](std::uint32_t g) {
            const auto& gate = shape.gates[g];
            return clearWay(shape, at.patch, at.uv,
                            besideGate(shape, at.instance, gate, sideOf(shape, gate, at.patch)).uv);
        };
        if (guessed == none ||
            std::ranges::any_of(std::span(shape.patchGates).subspan(patch.gate, patch.gates), seen)) {
            return out;
        }
        chosen = guessed;
        best = guess;
        aim = guessAim;
    }
    if (keptNode != none && keptAim > overM && kept < best + keepM) {
        best = kept;
        chosen = keptNode;
        aim = keptAim;
    }
    first = chosen;
    out.costM = best;
    out.distanceM = appeal_ ? aim + (chosen == toGoal ? 0 : length_[chosen]) : best;
    if (chosen < contactBase_ && aim < atCornerM &&
        shape.gates[(chosen - base_[at.instance.index]) / 2].portal == none) {
        chosen = next_[chosen];
        const auto on = chosen == toGoal ? goal_
                                         : besideGate(shape, at.instance,
                                                      shape.gates[(chosen - base_[at.instance.index]) / 2],
                                                      int((chosen - base_[at.instance.index]) % 2));
        aim = lengthBetween(shape, at.patch, at.cursor, at.uv, on.cursor, on.uv);
    }
    out.reachable = true;
    out.aimM = aim;
    if (chosen != toGoal && chosen < contactBase_) {
        out.gate = (chosen - base_[at.instance.index]) / 2;
        const int side = sideOf(shape, shape.gates[out.gate], at.patch);
        out.crosses = next_[chosen] == nodeOf(at.instance, out.gate, 1 - side);
    } else {
        out.crosses = chosen != toGoal;
    }
    if (patch.kind == PatchKind::Mesh) {
        measure(surfaces, at.instance, at.patch, std::size_t(-1));
        if (meshStep(surfaces, at, out)) {
            return out;
        }
    }
    if (chosen == toGoal) {
        const auto there = evaluate(shape, goal_.patch, goal_.cursor, goal_.uv);
        out.direction =
            within(patch.kind == PatchKind::Mesh ? there.at - here.at : towards(shape, at, here, goal_.uv),
                   here.normal);
        return out;
    }
    if (chosen >= contactBase_) {
        const auto c = (chosen - contactBase_) / 2;
        const int side = int((chosen - contactBase_) % 2);
        const auto border = side == 0 ? contacts_[c].borderA : contacts_[c].borderB;
        std::uint32_t cursor{};
        Vec2 uv{};
        // The nearest place of the stretch that touches.
        const auto& edge = shape.borders[border];
        const auto a = cornerOf(shape, edge, false), e = cornerOf(shape, edge, true) - a;
        const double from = side == 0 ? contacts_[c].fromA : contacts_[c].fromB,
                     to = side == 0 ? contacts_[c].toA : contacts_[c].toB, low = std::min(from, to),
                     high = std::max(from, to), slack = .1 * (high - low);
        const double share = std::clamp(math::dot(here.at - a, e) / std::max(math::dot(e, e), 1e-18),
                                        low + slack, high - slack);
        placeOn(shape, border, share, cursor, uv);
        const auto d = evaluate(shape, at.patch, cursor, uv).at - here.at;
        const double nearness = std::min(1., math::length(d) / overM);
        out.direction =
            within(within(d, here.normal) * nearness + outOver(shape, edge, here) * (1 - nearness * .8),
                   here.normal);
        return out;
    }
    const auto& gate = shape.gates[out.gate];
    const int side = sideOf(shape, gate, at.patch);
    if (!out.crosses) {
        out.direction = within(towards(shape, at, here, wide(gate.inside[side])), here.normal);
        return out;
    }
    // Over the border: at the gate, or where a portal has only that one, at its nearest place.
    auto border = gate.border[side];
    double share = side == 0 ? gate.share : 1 - gate.share;
    const auto& portal = shape.portals[gate.portal];
    if (portal.lengthM < 1.2) {
        double nearest = far;
        for (auto b = patch.border; b < patch.border + patch.borders; ++b) {
            const auto& edge = shape.borders[b];
            if (edge.portal != gate.portal) {
                continue;
            }
            const auto a = cornerOf(shape, edge, false), e = cornerOf(shape, edge, true) - a;
            const double s =
                std::clamp(math::dot(here.at - a, e) / std::max(math::dot(e, e), 1e-18), .05, .95);
            const double off = math::length(a + e * s - here.at);
            if (off < nearest) {
                nearest = off;
                border = b;
                share = s;
            }
        }
    }
    std::uint32_t cursor{};
    Vec2 uv{};
    placeOn(shape, border, share, cursor, uv);
    const auto d = evaluate(shape, at.patch, cursor, uv).at - here.at;
    const double nearness = std::min(1., math::length(d) / overM);
    const auto straight = patch.kind == PatchKind::Mesh ? within(d, here.normal)
                                                        : within(towards(shape, at, here, uv), here.normal);
    out.direction = within(
        straight * nearness + outOver(shape, shape.borders[border], here) * (1 - nearness * .8), here.normal);
    if (math::dot(out.direction, out.direction) < .5) {
        out.direction = straight;
    }
    return out;
}

void Route::plan(const Surfaces& surfaces, const SurfaceRef& at, std::vector<Stop>& out,
                 std::uint32_t keep) const {
    out.clear();
    Node node{};
    from(surfaces, at, keep, node);
    for (std::size_t k = 0; k < distance_.size() && node < toGoal; ++k) {
        Stop stop;
        if (node < contactBase_) {
            const auto index = slotOf(node);
            stop = {owners_[index], (node - base_[index]) / 2};
            stop.at = surfaces.shape(stop.instance).gates[stop.gate].at.wide();
        } else {
            const auto beside =
                placeOf(surfaces, contacts_[(node - contactBase_) / 2], int((node - contactBase_) % 2));
            stop = {beside.instance, none, evaluate(surfaces, beside).at};
        }
        // Of the two sides of a gate only one.
        if (stop.gate == none || out.empty() || out.back().gate != stop.gate ||
            !(out.back().instance == stop.instance)) {
            out.push_back(stop);
        }
        node = next_[node];
    }
}

bool Route::leadsThrough(const Surfaces& surfaces, const SurfaceRef& at, Instance instance,
                         std::uint32_t portal) const {
    std::vector<Stop> stops;
    plan(surfaces, at, stops);
    return std::ranges::any_of(stops, [&](const Stop& stop) {
        return stop.instance == instance && stop.gate != none &&
               surfaces.shape(instance).gates[stop.gate].portal == portal;
    });
}
} // namespace prkos::rhizome
