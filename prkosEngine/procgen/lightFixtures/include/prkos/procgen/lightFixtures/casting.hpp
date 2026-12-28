/// @file
/// @brief Lamps cast into the buildings of a level: each hung in its real room, round what stands in it, as
/// surfaces the building is drawn with.
/// @details A lamp hangs in one plane, `Lamp::beforeWallM` in front of the rear wall and always behind the
/// characters. In that plane:
///
/// 1. A mount's foot is the place on the cast wall, ceiling or floor (Building::section) its side and share
///    mean, the way in the wall's own normal there. Near a round corner it moves away from it, to where the
///    wall faces its side again. On an opening or right beside one there is no wall: that is a problem, not a
///    move.
/// 2. What the glass and the branches go round are the rounded corners of the room, its platforms and the
///    supports in it. Glass stays below the ceiling by as much as the ceiling's front edge hides.
/// 3. planLamp() makes the plan, in units of an eightieth of `Lamp::glassM`.
/// 4. The branches of all mounts and their seats become one outline, cast in depth as a building's supports
///    are (buildings::supportSurface()); round the glass its face follows the glass. Every balloon is a
///    closed body of its own. Out of the wall grows a boss of the wall's material, tangent to it all round,
///    which the metal comes out of; inside the boss there is no metal.
///
/// All of it is for the eye only: collision, walking lines and openings do not know lamps.
///
/// @code
///   using namespace prkos::lightFixtures;
///   auto built = prkos::buildings::generate(rooms, style);
///   const auto lamps = castLamps(document.fixtures, built, document.buildingStyle, document.perspective);
///   hang(lamps, built);                                          // extrude() draws them from now on
///   for (const auto& lamp : lamps) {
///       if (!lamp.problems.empty()) { /* lamp.id cannot be built like this: tell the designer */ }
///   }
///   // After an edit only the lamps that changed are made again:
///   const auto next = castLamps(document.fixtures, built, document.buildingStyle, document.perspective,
///   lamps);
/// @endcode
#pragma once
#include "prkos/geometry/perspective.hpp"
#include "prkos/procgen/buildings/buildings.hpp"
#include "prkos/procgen/lightFixtures/lamp.hpp"

#include <memory>
#include <span>
#include <vector>

namespace prkos::lightFixtures {
/// Characters reach this far behind the plane they move in; no lamp comes nearer to it.
inline constexpr double charactersReachM = .55;

/// @brief Why a lamp is not as its designer wants it.
struct LampProblem {
    enum class Kind : std::uint8_t {
        NoRoom,        ///< Its room does not exist: nothing is cast.
        NoDepth,       ///< Between the characters and the rear wall there is no room for its glass.
        NoWall,        ///< A mount's side has no wall there.
        OnOpening,     ///< A mount stands on an opening or right beside one.
        GlassOverlaps, ///< The balloons find no room beside each other.
        GlassTooSmall, ///< They found room only by becoming much smaller.
        NoWay,         ///< A branch finds no way round the glass.
        TouchesGlass,  ///< A branch touches glass it does not hold.
    };
    Kind kind{};
    Id mount;   ///< Of the mount or of the branch; empty when it is about all.
    Id balloon; ///< If it is about one.
    bool operator==(const LampProblem&) const = default;
};
/// @return The problem in words for a designer, a sentence without its end: "the mount stands on an opening".
const char* describe(LampProblem::Kind kind);

/// @brief Where a mount stands.
struct Foot {
    WorldPoint at;     ///< On the cast wall.
    WorldPoint inward; ///< Out of it into the room, unit.
    bool stands{};     ///< It has a wall.
};
/// @brief A place that gives light: a group of balloons near each other.
struct Glow {
    WorldPoint at;         ///< In the lamp's plane.
    double depthM{};       ///< Behind the building's front: just in front of the glass.
    double radiusM{};      ///< Of glass as large as the group's together.
    std::size_t balloon{}; ///< The first of the group.
};
/// @brief A lamp as derived.
struct CastLamp {
    Id id;
    std::optional<std::size_t> building; ///< Whose room it hangs in, into the buildings; none: NoRoom.
    double depthM{};                     ///< Of its middle plane behind the building's front.
    std::vector<Foot> feet;              ///< One for every mount.
    /// In the level's plane, metres. Empty when a mount has no wall: then nothing is cast.
    LampPlan plan;
    std::vector<Ring>
        blocked;     ///< What stands in its room in its plane, metres: glass and branches go round it.
    double clearM{}; ///< The middle of a branch keeps this far from it and from other glass.
    std::vector<Glow> glows;
    std::vector<LampProblem> problems; ///< Empty: it is as its designer wants it.
    std::shared_ptr<const buildings::FittingSurfaces> surfaces;
    std::uint64_t key{}; ///< Of everything it was derived from but its looks and its light.
};
/// @brief Cast the lamps of a level.
/// @param lamps Valid ones (Lamp::valid()).
/// @param built What buildings::generate() gave, with or without lamps already hung.
/// @param previous Lamps cast before: one derived from the same is taken as it is.
/// @return One for every lamp, in their order. Pure; some 20 ms for each that is made anew.
std::vector<CastLamp> castLamps(std::span<const Lamp> lamps, std::span<const buildings::Building> built,
                                const buildings::Style& style, const Perspective& view,
                                std::span<const CastLamp> previous = {});
/// @brief Hang cast lamps into their buildings (Building::fittings) in place of what hung there. The
/// fitting's number is the lamp's place among `lamps`.
void hang(std::span<const CastLamp> lamps, std::span<buildings::Building> built);

/// @brief A place on a room's sides, for a tool that puts mounts down.
struct MountPlace {
    Side side{};
    double at{};
    double farM{}; ///< How far from it the point lies it was looked for from.
};
/// @return The place on a room's sides nearest to a point in the plane of a lamp.
/// @param room The room's hollow (buildings::Hollow::box).
/// @param hiddenM How far below the ceiling its front edge hides that plane (Perspective::rise times the
/// depth): from anywhere there the ceiling is meant.
MountPlace placeNear(const Ring& room, WorldPoint point, double hiddenM = 0);
/// @return The point on the side of a room's hollow a mount means, before the cast wall is looked for.
WorldPoint pointOf(const Ring& room, Side side, double at);
} // namespace prkos::lightFixtures
