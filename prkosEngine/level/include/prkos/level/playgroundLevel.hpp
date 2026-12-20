/// @file
/// @brief A playground (prkos/procgen/playground) as a level: an ordinary one, which keeps nothing of the
/// profile or the options it was made with.
/// @code
///   const auto made = prkos::playground::generate(her, options);
///   prkos::LevelDocument level = prkos::playgroundLevel(made, options);
///   level.save("playground.json");                    // opens, and plays, without the profile
/// @endcode
#pragma once
#include "prkos/level/levelDocument.hpp"
#include "prkos/procgen/playground/playground.hpp"

namespace prkos {
/// @param options Those it was made with: the seed of the rock and, with visuals, the palettes.
/// @return The level, valid. What is solid in it does not depend on `Options::visuals`.
/// @throws std::invalid_argument when it would be wider than terrainMaximumWidthM.
LevelDocument playgroundLevel(const playground::Playground& made, const playground::Options& options);
} // namespace prkos
