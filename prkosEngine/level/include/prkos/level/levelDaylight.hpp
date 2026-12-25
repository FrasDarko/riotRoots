/// @file
/// @brief The daylight of a level (prkos/geometry/daylight.hpp): how much of the sky and of the sun reaches
/// its dark caves (terrain::scene::CaveLight, worked out with the terrain). Everywhere else there is all of
/// it, and a level without a dark cave has no field at all.
///
/// With its buildings (daylightIn) a level is also dark in its rooms and tunnels under the ground: where
/// there is no window it is night. Some daylight comes in from the open and from lit rooms through openings
/// and fades within `daylightReachM`.
///
/// @code
///   prkos::LevelDaylight daylight;                       // keep it with the level
///   auto light = daylight.update(terrain);               // after an edit, or every frame: cached
///   auto all = prkos::daylightIn(terrain.get(), built);  // once, with the rooms (buildings as cast)
///   renderer.draw(camera, viewport, look, false, {.rock = rock, .daylight = light});
/// @endcode
#pragma once
#include "prkos/geometry/daylight.hpp"
#include "prkos/level/levelTerrain.hpp"
#include "prkos/procgen/buildings/buildings.hpp"

#include <memory>
#include <span>

namespace prkos {
/// How far daylight comes into a dark room through an opening, metres along the way.
inline constexpr double daylightReachM = 5;
/// @brief The light in the caves of a level and in its rooms and tunnels under the ground.
/// @details A room lies under the ground when most of it is where the terrain has rock. Its windows count
/// when they go through the wall (not a vent). @param terrain Null: no cave and no ground, and so no field.
/// @param built Its buildings as cast (prkos::castBuildings); none: only the caves.
geometry::Daylight daylightIn(const LevelTerrain* terrain, std::span<const buildings::Building> built);

/// @brief The light of a level, worked out again only when its terrain changes.
class LevelDaylight {
public:
    /// @return The light in the caves of `terrain` (null: none, and so no field); the same object until
    /// another terrain is given.
    std::shared_ptr<const geometry::Daylight> update(const std::shared_ptr<const LevelTerrain>& terrain);

private:
    std::shared_ptr<const LevelTerrain> input;
    std::shared_ptr<const geometry::Daylight> latest;
};
} // namespace prkos
