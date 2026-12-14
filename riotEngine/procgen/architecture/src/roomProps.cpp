/// @file
/// @brief Branching supports under room corners that nothing carries at floor level, cast in the
/// sections of the columns under a deck (riot/procgen/structure/sections.hpp).
#include "riot/core/localSeed.hpp"
#include "riot/geometry/polygonChecks.hpp"
#include "riot/procgen/architecture/roomBoundary.hpp"
#include "riot/procgen/structure/sections.hpp"
#include "roomPlanning.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace riot::architecture::enclosure {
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
    // The arms meet the slab's underside where a deck's arms meet its girder, a little inside it so
    // that the fused casting leaves no gap under the slab.
    organic::Path datum{room.mark->id, floor};
    for (auto& p : datum.points) {
        p.y += slabDepth(room, "floor") - girderM - .05;
    }

    // The outer arm carries the whole wall, out to its face at the sill.
    const auto& wall = room.building.profiles.at(side);
    const double face = corner.x - inward *
                                       roomThickness(choice(*room.mark, side).thicknessM,
                                                     wall.back().y - wall.front().y, true, false) *
                                       1.32;
    const double slab = slabDepth(room, "floor");
    if (foot.position.y - organic::profile(datum, foot.position.x) - girderM - .05 < columnM) {
        return {plinth(room, side, bed, face, slab)};
    }
    struct Arm {
        double tip, drop, entropy;
    };
    std::vector<Arm> arms;
    const double x = foot.position.x;
    for (const double tip : {x + inward * cast.reach, cast.outer ? face : x}) {
        const double h =
            foot.position.y - std::max(organic::profile(datum, tip), organic::profile(datum, x)) - .43;
        if (std::abs(tip - x) < .6 || h < .55) {
            continue;
        }
        const double entropy =
            localSeed(seed, {room.mark->id, Id(side.begin(), side.end()), std::int64_t(tip > x)}) /
            4294967296.;
        arms.push_back(
            {tip, std::min({h * .81, 6., .55 + std::abs(tip - x) * (.50 + .33 * entropy)}), entropy});
    }
    std::vector<organic::Part> parts(1);
    double top = organic::profile(datum, x) + .24;
    for (const auto& arm : arms) {
        // Unlike a deck column's, the arms have no neck: they run into the slab right up to the column.
        parts.push_back(organic::shoulder(datum, foot, arm.tip, arm.drop, false, arm.entropy, 0.));
        if (parts.back().neckY) {
            top = std::min(top, *parts.back().neckY + .07);
        }
    }
    parts.front() = organic::column(foot, top);
    // A prop under the wall carries its foot: the casting rises to the wall's sill out to its face,
    // behind the slab's end.
    if (cast.sill &&
        (x == corner.x || std::ranges::any_of(arms, [&](const auto& arm) { return arm.tip == face; }))) {
        const double left = std::min(face, corner.x), right = std::max(face, corner.x);
        const double under = organic::profile(datum, corner.x) + girderM;
        parts.push_back({room.mark->id,
                         "sill",
                         {{left, corner.y - .03}, {right, corner.y - .03}, {right, under}, {left, under}},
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
} // namespace riot::architecture::enclosure
