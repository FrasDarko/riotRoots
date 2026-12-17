/// @file
/// @brief Branching supports under room corners that nothing carries at floor level, cast in the
/// sections of the columns under a deck (prkos/procgen/structure/sections.hpp).
#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/polygonChecks.hpp"
#include "prkos/procgen/architecture/roomBoundary.hpp"
#include "prkos/procgen/structure/sections.hpp"
#include "roomPlanning.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <string>

namespace prkos::architecture::enclosure {
namespace {
constexpr double girderM = .285; ///< How far a deck's datum lies under its walking line.
// A pedestal under the wall for a receiver too close under the slab for a column: the wall's sill
// carried down to the receiver, its foot flaring both ways in concave fillets.
organic::Part plinth(const Room& room, const std::string& side, const Ring& bed, double face, double slab) {
    const auto& floor = room.building.profiles.at("floor");
    const double inward = side == "left" ? 1. : -1.;
    const auto corner = side == "left" ? floor.front() : floor.back();
    const double inner = corner.x + inward * .12;
    auto ground = [&](double x) {
        const auto y = sampleSurface(bed, x);
        return (y ? *y : corner.y + slab) + .05;
    };
    const double fillet = std::clamp(.5 * (ground(corner.x) - corner.y - slab), .08, .35);
    constexpr int steps = 8;
    Ring outline{{face, corner.y}, {inner, corner.y}};
    // Down the inner face, flaring into the room at the foot, along the receiver and up the outer face.
    for (const double edge : {inner, face}) {
        const double direction = edge == inner ? inward : -inward, foot = ground(edge);
        for (int i = 0; i <= steps; ++i) {
            const double t = double(edge == inner ? i : steps - i) / steps, angle = t * std::numbers::pi / 2;
            outline.push_back({edge + direction * fillet * (1. - std::cos(angle)),
                               foot - fillet + fillet * std::sin(angle)});
        }
    }
    return {room.mark->id, "plinth", std::move(outline), {}, {}, {}};
}
// One limb of a prop: a branch tapering from `from` to the slab's underside at `to`. It leaves at a
// lean towards its tip and arrives upright, its head flaring into the slab as a capital does.
struct Limb {
    WorldPoint from, to;
    double base, tip; ///< Half widths at the root and under the capital.
    double lean;      ///< How far towards its tip the limb leaves its root, 0 = straight up.
    WorldPoint control(int k) const {
        const double rise = from.y - to.y;
        return k == 0   ? from
               : k == 1 ? WorldPoint{from.x + (to.x - from.x) * lean, from.y - rise * .32}
               : k == 2 ? WorldPoint{to.x, to.y + rise * .36}
                        : to;
    }
    WorldPoint at(double t) const {
        const double s = 1 - t, w[] = {s * s * s, 3 * s * s * t, 3 * s * t * t, t * t * t};
        WorldPoint p{};
        for (int k = 0; k < 4; ++k) {
            p.x += w[k] * control(k).x;
            p.y += w[k] * control(k).y;
        }
        return p;
    }
    double halfAt(double t) const {
        const double capital = std::pow(std::max(0., (t - .74) / .26), 2.);
        return base + (tip - base) * std::pow(t, .75) + .17 * capital;
    }
    organic::Part part(const Id& id, std::string kind) const {
        constexpr int steps = 36;
        Ring left, right, spine;
        for (int i = 0; i <= steps; ++i) {
            const double t = double(i) / steps, e = 1e-3;
            const auto p = at(t), a = at(std::max(0., t - e)), b = at(std::min(1., t + e));
            const double length = std::max(1e-9, std::hypot(b.x - a.x, b.y - a.y));
            const WorldPoint normal{(a.y - b.y) / length, (b.x - a.x) / length};
            const double h = halfAt(t);
            left.push_back({p.x + normal.x * h, p.y + normal.y * h});
            right.push_back({p.x - normal.x * h, p.y - normal.y * h});
            spine.push_back(p);
        }
        Ring outline = std::move(left);
        outline.insert(outline.end(), right.rbegin(), right.rend());
        return {id, std::move(kind), std::move(outline), {}, {}, {}};
    }
};
} // namespace

std::vector<PropLayout> propLayouts(const Room& room) {
    const auto& floor = room.building.profiles.at("floor");
    const double span = floor.back().x - floor.front().x;
    const double offset = std::min(std::clamp(.16 * span, .6, 1.4), .25 * span);
    std::vector<PropLayout> layouts;
    // Two props share the floor: their inner arms stop short of each other.
    if (offset >= .5) {
        layouts.push_back({offset, std::min(1.1 * offset + .3, .45 * span - offset)});
        layouts.push_back({.5 * offset, std::min(.8 * offset + .3, .45 * span - .5 * offset)});
    }
    layouts.push_back({0., std::min(.9, .4 * span)});
    return layouts;
}

std::vector<organic::Part> propParts(const Room& room, const std::string& side, const Mount& foot,
                                     const Ring& bed, PropCast cast, std::uint32_t seed) {
    const auto& floor = room.building.profiles.at("floor");
    const double inward = side == "left" ? 1. : -1.;
    const auto corner = side == "left" ? floor.front() : floor.back();
    const double slab = slabDepth(room, "floor");
    // The underside of the floor slab, and the datum a deck's arms would hang from.
    organic::Path datum{room.mark->id, floor};
    for (auto& p : datum.points) {
        p.y += slab - girderM - .05;
    }
    auto under = [&](double x) { return organic::profile(datum, x) + girderM + .05; };

    // The outer limb carries the whole wall, out to its face at the sill.
    const auto& wall = room.building.profiles.at(side);
    const double face = corner.x - inward *
                                       roomThickness(choice(*room.mark, side).thicknessM,
                                                     wall.back().y - wall.front().y, true, false) *
                                       1.32;
    const double x = foot.position.x, height = foot.position.y - under(x);
    if (height - girderM - .05 < columnM) {
        return {plinth(room, side, bed, face, slab)};
    }
    // The trunk forks a little above its middle; how far, how the limbs lean and where the twig
    // springs vary from prop to prop.
    auto entropy = [&](std::int64_t key) {
        return localSeed(seed, {room.mark->id, Id(side.begin(), side.end()), key}) / 4294967296.;
    };
    const double fork = foot.position.y - std::max(.5, height * (.42 + .16 * entropy(0)));
    const double half = std::clamp(.36 + .017 * (foot.position.y - fork), .38, .70);
    std::vector<organic::Part> parts{organic::column(foot, fork - .12)};
    // The limbs, by their place in `cast.dropped`: out to the wall, the long inner one, a short inner
    // one, and a twig springing from the long one further in.
    const double inner = cast.reach, span = std::abs(floor.back().x - floor.front().x);
    const std::array<double, 4> tips{
        face + inward * .22, x + inward * inner, x + inward * inner * .45,
        x + inward * std::min(inner + .75 + .4 * entropy(3), .5 * span - std::abs(x - corner.x))};
    const std::array<bool, 4> wanted{cast.outer && std::abs(tips[0] - x) >= .3, inner >= .6, inner >= 1.5,
                                     inner >= 1.2 && std::abs(tips[3] - x) > inner + .5};
    std::array<std::optional<Limb>, 4> limbs;
    for (size_t k = 0; k < tips.size(); ++k) {
        if (!wanted[k] || (cast.dropped & (1u << k)) || (k == 3 && !limbs[1])) {
            continue;
        }
        const double lean = .32 + .28 * entropy(std::int64_t(k) + 10);
        if (k == 3) {
            // The twig leaves the long limb halfway up, as thick as the limb is there.
            const auto& from = *limbs[1];
            const double t = .42 + .16 * entropy(13);
            limbs[k] = Limb{from.at(t), {tips[k], under(tips[k]) - .06}, from.halfAt(t) * .78, .07, lean};
        } else {
            const double side_ = tips[k] > x ? 1. : -1.;
            limbs[k] = Limb{{x + side_ * half * .25, fork},
                            {tips[k], under(tips[k]) - .06},
                            half * (k == 0   ? .62
                                    : k == 1 ? .58
                                             : .46),
                            k == 0 ? .1 : .08,
                            lean};
        }
        parts.push_back(limbs[k]->part(room.mark->id, "limb" + std::to_string(k)));
    }
    // A prop under the wall carries its foot: the casting rises to the wall's sill out to its face,
    // behind the slab's end.
    if (cast.sill && (x == corner.x || limbs[0])) {
        const double left = std::min(face, corner.x), right = std::max(face, corner.x);
        const double low = organic::profile(datum, corner.x) + girderM;
        parts.push_back({room.mark->id,
                         "sill",
                         {{left, corner.y - .03}, {right, corner.y - .03}, {right, low}, {left, low}},
                         {},
                         {},
                         {}});
    }
    return parts;
}

Prop fuseProp(const Mount& foot, std::span<const organic::Part> parts) {
    auto rings = organic::unite(parts);
    auto area = [](const Ring& ring) {
        double sum = 0.;
        for (size_t i = 0; i < ring.size(); ++i) {
            const auto a = ring[i], b = ring[(i + 1) % ring.size()];
            sum += a.x * b.y - b.x * a.y;
        }
        return std::abs(sum);
    };
    const auto outer = std::ranges::max_element(rings, {}, area);
    Prop prop{foot, std::move(*outer)};
    // The parts overlap, so every other ring is an aperture inside the casting.
    for (auto it = rings.begin(); it != rings.end(); ++it) {
        if (it != outer && insidePolygon(it->front(), prop.outline)) {
            prop.holes.push_back(std::move(*it));
        }
    }
    return prop;
}

bool propFits(const Room& room, const organic::Part& part, const Id& receiver, double footY,
              const std::vector<Room>& rooms, const Site& site) {
    // Touching another room or a protected volume is allowed; entering it is not.
    auto enters = [&](Bounds q) {
        return geometry::obstructed(
            part.outline, {{}, {q.left + jointM, q.right - jointM, q.top + jointM, q.bottom - jointM}});
    };
    if (std::ranges::any_of(site.protectedSpace, [&](const auto& space) { return enters(space.bounds); }) ||
        std::ranges::any_of(
            rooms, [&](const auto& peer) { return peer.mark != room.mark && enters(peer.mark->bounds); })) {
        return false;
    }
    const auto x = std::ranges::minmax(part.outline, {}, &WorldPoint::x);
    const auto y = std::ranges::minmax(part.outline, {}, &WorldPoint::y);
    // No route may run through the casting or within a runner's height under it.
    for (const auto& route : site.fitSurfaces) {
        if (route.id == receiver) {
            continue;
        }
        for (auto p : profileSpan(route.points, false, x.min.x, x.max.x)) {
            if (p.y >= y.min.y && p.y <= y.max.y + personM) {
                return false;
            }
        }
    }
    // Nor may any of it but the sole stand in the ground.
    return std::ranges::none_of(site.ground, [&](const auto& entry) {
        return std::ranges::any_of(part.outline,
                                   [&](auto p) { return p.y < footY - .3 && entry.second->contains(p); });
    });
}
} // namespace prkos::architecture::enclosure
