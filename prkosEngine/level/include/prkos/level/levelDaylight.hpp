/// @file
/// @brief The daylight of a level: how much of the sky and of the sun reaches the inside of its rooms and
/// tunnels and its dark caves (prkos/geometry/daylight.hpp), worked out from what its generators made.
/// @details Every room with a shell (architecture::Building::shell) is an enclosure as far as its pieces
/// reach. Its physical pieces stop the light, glass does not, and neither does its rear wall, which stands
/// behind the plane; the ground with the rooms dug into it (ConstructionIslands::ground) stops it too. Its
/// rear windows (openings of the boundary "rear" marked as windows) let in the light outside them: none
/// where they look into rock, a dark cave's (terrain::scene::CaveLight) in one, all of it in the open.
/// Outside the rooms the light is the caves'. A generator of rooms takes part by describing its rooms the
/// same way: their pieces, which of them are physical, and their rear windows.
///
/// @code
///   prkos::LevelDaylight daylight;                                        // keep it with the level
///   auto light = daylight.update(islands, terrain.get(), document.perspective);   // after an edit, or
///   renderer.draw(scene, camera, viewport, look, false, {rock, earth, light});    // every frame: cached
/// @endcode
#pragma once
#include "prkos/geometry/daylight.hpp"
#include "prkos/level/constructionIslands.hpp"
#include "prkos/level/levelTerrain.hpp"

namespace prkos {
/// @return What a level's light is worked out from: its rooms, its dug ground and its caves.
geometry::DaylightScene daylightScene(const ConstructionIslands& islands, const LevelTerrain* terrain,
                                      const Perspective& view);
/// @brief The light of a level, worked out again only when its rooms, its ground or its terrain change.
class LevelDaylight {
public:
    /// @return The light of the published islands on `terrain` (null: none) seen in `view`; the same
    /// object until one of them changes.
    std::shared_ptr<const geometry::Daylight> update(const ConstructionIslands& islands,
                                                     const LevelTerrain* terrain, const Perspective& view);
    /// @return The light of `terrain` alone: that of its caves.
    std::shared_ptr<const geometry::Daylight> update(const LevelTerrain* terrain, const Perspective& view);
    /// @return Milliseconds the last change took to work out.
    double lastMs() const {
        return ms;
    }

private:
    std::vector<const void*> inputs;
    double sunDeg{};
    std::shared_ptr<const geometry::Daylight> latest;
    double ms{};
};
} // namespace prkos
