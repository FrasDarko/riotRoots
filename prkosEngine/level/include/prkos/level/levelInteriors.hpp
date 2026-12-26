/// @file
/// @brief The insides of a level's buildings, furnished by rules: so far their lights.
/// @details The level names a plan and says what some rooms are for (LevelDocument::interiors); where the
/// lights hang follows from the buildings as cast and is worked out again whenever either changes.
///
/// @code
///   const auto spaces = prkos::surveyInteriors(document, built, terrain.get());   // once, with the cast
///   const auto plan = prkos::interiors::LightPlan::load(assets / "lighting/default.json");
///   auto lamps = prkos::placedLamps(spaces, plan);     // again after a change of the plan
///   look.lamps = prkos::paint::levelLamps(lamps, document.perspective);
/// @endcode
#pragma once
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/levelTerrain.hpp"
#include "prkos/procgen/interiors/lightPlan.hpp"
#include "prkos/procgen/interiors/survey.hpp"

#include <span>
#include <vector>

namespace prkos {
/// @return Its rooms and tunnels, measured (interiors::survey).
/// @param built Its buildings as cast (prkos::castBuildings). @param terrain Null: no rock.
std::vector<interiors::Space> surveyInteriors(const LevelDocument& document,
                                              std::span<const buildings::Building> built,
                                              const LevelTerrain* terrain);
/// @return The lights the plan hangs in these rooms, as lamps of the level. They are derived: never saved.
std::vector<LevelLamp> placedLamps(std::span<const interiors::Space> spaces,
                                   const interiors::LightPlan& plan);
} // namespace prkos
