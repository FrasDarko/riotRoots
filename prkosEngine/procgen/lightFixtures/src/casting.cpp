#include "prkos/procgen/lightFixtures/casting.hpp"
#include "placing.hpp"
#include "planar.hpp"
#include "prkos/geometry/planeField.hpp"
#include "surfaces.hpp"

#include <algorithm>
#include <cstring>
#include <type_traits>

namespace prkos::lightFixtures {
namespace {
constexpr double unitsPerGlass = 80; // of the plan, where a balloon between two mounts is about as long
constexpr double leastGlass = 20;    // units: half as wide as one held by a single branch
constexpr double oneGlowM = 1.4;     // balloons nearer than this to the first of a group glow as one

/// @brief A hash of the numbers something is derived from (FNV-1a over their bytes).
class Key {
public:
    template <class T> void add(const T& value) {
        static_assert(std::is_arithmetic_v<T>);
        unsigned char bytes[sizeof(T)];
        std::memcpy(bytes, &value, sizeof(T));
        for (const auto byte : bytes) {
            state = (state ^ byte) * 1099511628211ull;
        }
    }
    void add(WorldPoint p) {
        add(p.x);
        add(p.y);
    }
    std::uint64_t value() const {
        return state;
    }

private:
    std::uint64_t state = 14695981039346656037ull;
};

PlanInput inputOf(const Lamp& lamp, const detail::Place& place, double unitM) {
    using namespace detail;
    const WorldPoint origin{place.frame.left, place.frame.top};
    const double scale = 1 / unitM;
    PlanInput input;
    input.width = (place.frame.right - place.frame.left) * scale;
    input.height = (place.frame.bottom - place.frame.top) * scale;
    input.seed = lamp.seed;
    input.shape = lamp.shape;
    input.longestGlass = unitsPerGlass;
    input.leastGlass = leastGlass;
    input.flare = 0; // the boss in the wall is the foot
    for (const auto& standing : place.standing) {
        input.mounts.push_back(
            {(standing.foot.at - origin) * scale, standing.foot.inward, standing.hiddenM * scale});
    }
    for (std::size_t b = 0; b < lamp.balloons.size(); ++b) {
        auto& balloon = input.balloons.emplace_back();
        for (std::size_t c = 0; c < lamp.balloons[b].contacts.size(); ++c) {
            balloon.contacts.push_back({mountOf(lamp, b, c), lamp.balloons[b].contacts[c].moveM * scale});
        }
    }
    for (const auto& ring : place.blocked) {
        Ring& blocked = input.blocked.emplace_back();
        for (const auto p : ring) {
            blocked.push_back((p - origin) * scale);
        }
    }
    return input;
}

/// The plan in the level's plane.
void toMetres(LampPlan& plan, const detail::Place& place, double unitM) {
    using namespace detail;
    const auto move = [&](WorldPoint& p) { p = WorldPoint{place.frame.left, place.frame.top} + p * unitM; };
    const auto line = [&](std::vector<WorldPoint>& points, std::vector<double>& radii) {
        std::ranges::for_each(points, move);
        for (double& radius : radii) {
            radius *= unitM;
        }
    };
    for (auto& glass : plan.glass) {
        move(glass.center);
        glass.radius *= unitM;
        std::ranges::for_each(glass.rim, move);
        for (auto& contact : glass.contacts) {
            move(contact.point);
        }
    }
    for (auto& branch : plan.branches) {
        line(branch.points, branch.radii);
        std::ranges::for_each(branch.straight, move);
    }
    for (auto& seat : plan.seats) {
        line(seat.points, seat.radii);
    }
    for (auto& crossing : plan.crossings) {
        move(crossing.at);
    }
}

LampProblem problemOf(const PlanProblem& found, const Lamp& lamp) {
    using Kind = LampProblem::Kind;
    const auto kind = [&] {
        switch (found.kind) {
        case PlanProblem::Kind::GlassOverlaps:
            return Kind::GlassOverlaps;
        case PlanProblem::Kind::GlassTooSmall:
            return Kind::GlassTooSmall;
        case PlanProblem::Kind::NoWay:
            return Kind::NoWay;
        default:
            return Kind::TouchesGlass;
        }
    }();
    const bool branch = kind == Kind::NoWay || kind == Kind::TouchesGlass;
    return {.kind = kind,
            .mount = branch ? lamp.mounts[found.mount].id : Id{},
            .balloon = found.glass ? lamp.balloons[*found.glass].id : Id{}};
}

/// Balloons near each other glow as one, each counting by its area.
std::vector<Glow> glowsOf(const LampPlan& plan, const detail::Place& place) {
    using namespace detail;
    std::vector<Glow> glows;
    std::vector<bool> taken(plan.glass.size());
    for (std::size_t first = 0; first < plan.glass.size(); ++first) {
        if (taken[first]) {
            continue;
        }
        double area = 0;
        WorldPoint middle{};
        for (std::size_t k = first; k < plan.glass.size(); ++k) {
            if (taken[k] || distance(plan.glass[k].center, plan.glass[first].center) > oneGlowM) {
                continue;
            }
            taken[k] = true;
            const double own =
                std::abs(geometry::ringArea(Ring(plan.glass[k].rim.begin(), plan.glass[k].rim.end())));
            area += own;
            middle = middle + plan.glass[k].center * own;
        }
        // In free space: in the balloon nearest to the middle of the group.
        middle = middle * (1 / std::max(area, 1e-12));
        const auto nearest = std::ranges::min_element(
            plan.glass, {}, [&](const Glass& glass) { return distance(glass.center, middle); });
        glows.push_back({.at = lerp(middle, nearest->center, .5),
                         .depthM = std::max(0., place.depthM - place.mostGlassDepthM),
                         .radiusM = std::sqrt(area / std::numbers::pi),
                         .balloon = first});
    }
    return glows;
}

std::uint64_t keyOf(const Lamp& lamp, const detail::Place& place) {
    Key key;
    key.add(lamp.generator);
    key.add(lamp.seed);
    key.add(lamp.glassM);
    const Shape& s = lamp.shape;
    for (const double value : {s.size, s.shape, s.variation, s.length, s.spread, s.bend, s.forkAt, s.thick,
                               s.wrap, s.gravity, place.depthM, place.mostGlassDepthM, place.frame.left,
                               place.frame.right, place.frame.top, place.frame.bottom}) {
        key.add(value);
    }
    for (std::size_t b = 0; b < lamp.balloons.size(); ++b) {
        key.add(lamp.balloons[b].contacts.size());
        for (std::size_t c = 0; c < lamp.balloons[b].contacts.size(); ++c) {
            key.add(mountOf(lamp, b, c));
            key.add(lamp.balloons[b].contacts[c].moveM);
        }
    }
    for (const auto& standing : place.standing) {
        key.add(standing.foot.stands);
        key.add(standing.foot.at);
        key.add(standing.foot.inward);
        for (const auto p : standing.wall.points) {
            key.add(p);
        }
    }
    for (const auto& ring : place.blocked) {
        for (const auto p : ring) {
            key.add(p);
        }
    }
    return key.value();
}
} // namespace

const char* describe(LampProblem::Kind kind) {
    switch (kind) {
    case LampProblem::Kind::NoRoom:
        return "its room does not exist";
    case LampProblem::Kind::NoDepth:
        return "the building is too shallow for glass of this size behind the characters";
    case LampProblem::Kind::NoWall:
        return "there is no wall where the mount stands";
    case LampProblem::Kind::OnOpening:
        return "the mount stands on an opening or right beside one";
    case LampProblem::Kind::GlassOverlaps:
        return "the balloons have no room beside each other";
    case LampProblem::Kind::GlassTooSmall:
        return "a balloon has too little room";
    case LampProblem::Kind::NoWay:
        return "a branch finds no way to its balloon";
    case LampProblem::Kind::TouchesGlass:
        return "a branch touches a balloon it does not hold";
    }
    return "";
}

std::vector<CastLamp> castLamps(std::span<const Lamp> lamps, std::span<const buildings::Building> built,
                                const buildings::Style& style, const Perspective& view,
                                std::span<const CastLamp> previous) {
    std::vector<CastLamp> cast;
    for (const auto& lamp : lamps) {
        const auto place = detail::placeOf(lamp, built, style, view);
        CastLamp& made = cast.emplace_back();
        made.id = lamp.id;
        made.building = place.building;
        made.depthM = place.depthM;
        made.problems = place.problems;
        made.blocked = place.blocked;
        made.clearM = clearWay * lamp.glassM / unitsPerGlass;
        for (const auto& standing : place.standing) {
            made.feet.push_back(standing.foot);
        }
        made.key = keyOf(lamp, place);
        if (!place.building ||
            !std::ranges::all_of(made.feet, [](const Foot& foot) { return foot.stands; })) {
            continue;
        }
        const auto before = std::ranges::find_if(
            previous, [&](const CastLamp& p) { return p.key == made.key && p.id == made.id && p.surfaces; });
        if (before != previous.end()) {
            made.plan = before->plan;
            made.glows = before->glows;
            made.surfaces = before->surfaces;
        } else {
            const double unitM = lamp.glassM / unitsPerGlass;
            made.plan = planLamp(inputOf(lamp, place, unitM));
            toMetres(made.plan, place, unitM);
            made.glows = glowsOf(made.plan, place);
            made.surfaces = std::make_shared<const buildings::FittingSurfaces>(
                detail::surfacesOf(made.plan, place, unitM));
        }
        for (const auto& problem : made.plan.problems) {
            made.problems.push_back(problemOf(problem, lamp));
        }
    }
    return cast;
}

void hang(std::span<const CastLamp> lamps, std::span<buildings::Building> built) {
    for (auto& building : built) {
        building.fittings.clear();
    }
    for (std::size_t k = 0; k < lamps.size(); ++k) {
        if (lamps[k].building && lamps[k].surfaces) {
            built[*lamps[k].building].fittings.push_back({lamps[k].id, std::uint16_t(k), lamps[k].surfaces});
        }
    }
}
} // namespace prkos::lightFixtures
