/// @file
/// @brief Internal: where a lamp hangs in the building of its room, before it is planned.
#pragma once
#include "prkos/procgen/lightFixtures/casting.hpp"

namespace prkos::lightFixtures::detail {
/// @brief The cast wall round a mount's foot, laid out by its length: 0 at the foot, `stepM` from point to
/// point.
struct WallLine {
    static constexpr double stepM = .025, reachM = .6;
    std::vector<WorldPoint> points;  ///< An odd number, the foot in the middle.
    std::vector<WorldPoint> normals; ///< Into the room, unit.
    struct At {
        WorldPoint point, normal;
    };
    At at(double along) const;
    /// @return How far along the wall and how far from it a point lies.
    WorldPoint project(WorldPoint p) const;
};
struct Standing {
    Foot foot;
    WallLine wall;    ///< Empty when it does not stand.
    double hiddenM{}; ///< How far down from it the ceiling's front edge hides what hangs there.
};
/// @brief Everything about a lamp's surroundings that shapes it.
struct Place {
    std::optional<std::size_t> building;
    double depthM{};
    double mostGlassDepthM{}; ///< How far the glass may reach to the front and to the back of that.
    Bounds frame{};           ///< Which the glass stays in.
    std::vector<Standing> standing;
    std::vector<Ring> blocked; ///< Convex, metres.
    std::vector<LampProblem> problems;
};
Place placeOf(const Lamp& lamp, std::span<const buildings::Building> built, const buildings::Style& style,
              const Perspective& view);
} // namespace prkos::lightFixtures::detail
