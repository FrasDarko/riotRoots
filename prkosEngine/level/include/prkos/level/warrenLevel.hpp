/// @file
/// @brief A warren (prkos/procgen/warren) as a level: an ordinary one, which keeps nothing of the profile or
/// the options it was made with.
/// @code
///   const auto made = prkos::warren::generate(her, options);
///   prkos::warrenLevel(made, options).save("lantern-hall.json");
/// @endcode
#pragma once
#include "prkos/level/levelDocument.hpp"
#include "prkos/procgen/warren/warren.hpp"

namespace prkos {
/// @return The level, valid: ochre rock, thin night fog, and the warren's lamps as light strips.
/// @throws std::invalid_argument when it would be wider than terrainMaximumWidthM.
LevelDocument warrenLevel(const warren::Warren& made, const warren::Options& options);
} // namespace prkos
