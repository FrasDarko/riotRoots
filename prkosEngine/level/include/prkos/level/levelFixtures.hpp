/// @file
/// @brief The lamps cast into a level's buildings (LevelDocument::fixtures): hung in them, and as lights.
///
/// @code
///   auto built = prkos::castBuildings(document, terrain);
///   const auto lamps = prkos::hangFixtures(document, built);       // built is drawn with them from now on
///   for (const auto& light : prkos::fixtureLights(document.fixtures, document.perspective, lamps)) { /*
///   light.position, light.depthM */ }
/// @endcode
#pragma once
#include "prkos/level/levelDocument.hpp"
#include "prkos/procgen/lightFixtures/casting.hpp"

#include <span>
#include <vector>

namespace prkos {
/// @brief Cast the level's lamps into its buildings: only what is drawn of these changes
/// (buildings::Building::fittings).
/// @param previous What an earlier call returned: a lamp derived from the same is not made again.
/// @return One for every lamp, in the level's order.
std::vector<lightFixtures::CastLamp> hangFixtures(const LevelDocument& document,
                                                  std::span<buildings::Building> built,
                                                  std::span<const lightFixtures::CastLamp> previous = {});
/// @param cast Those lamps as cast, one for each.
/// @return The lights of the lamps that burn, one for every group of balloons near each other. Their
/// identifiers stay the same as long as the lamp and the group's first balloon do.
std::vector<LevelLamp> fixtureLights(std::span<const lightFixtures::Lamp> lamps, const Perspective& view,
                                     std::span<const lightFixtures::CastLamp> cast);
} // namespace prkos
