/// @file
/// @brief The daylight of a level (prkos/geometry/daylight.hpp): how much of the sky and of the sun reaches
/// its dark caves (terrain::scene::CaveLight, worked out with the terrain). Everywhere else there is all of
/// it, and a level without a dark cave has no field at all.
///
/// @code
///   prkos::LevelDaylight daylight;                       // keep it with the level
///   auto light = daylight.update(terrain);               // after an edit, or every frame: cached
///   renderer.draw(camera, viewport, look, false, {.rock = rock, .daylight = light});
/// @endcode
#pragma once
#include "prkos/geometry/daylight.hpp"
#include "prkos/level/levelTerrain.hpp"

#include <memory>

namespace prkos {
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
