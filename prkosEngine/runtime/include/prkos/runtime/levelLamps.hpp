/// @file
/// @brief The lamps of a level as the renderer takes them: those placed in it, and those cast into its
/// buildings with their light and their looks.
///
/// @code
///   look.lamps = prkos::paint::levelLamps(document.atmosphere.lamps, document.perspective);
///
///   const auto cast = prkos::hangFixtures(document, built);
///   std::ranges::move(prkos::paint::fixtureLamps(document.fixtures, document.perspective, cast),
///   std::back_inserter(look.lamps)); backdrop.fixtures = prkos::paint::fixtureLooks(document.fixtures);  //
///   made again when a look changes
/// @endcode
#pragma once
#include "prkos/geometry/perspective.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/levelFixtures.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <memory>
#include <span>
#include <vector>

namespace prkos::paint {
/// @brief Every lamp of a level, in its order: drawn where its depth puts it in `view`, its light seen, and
/// told apart by a number that stays the same while its Id does, in a range no other source of light uses.
std::vector<Lamp> levelLamps(std::span<const LevelLamp> lamps, const Perspective& view);
/// @return The light of the lamps cast into the buildings (fixtureLights()). Their glass is what is seen of
/// them, drawn with the buildings; the lights themselves are not (Lamp::seen).
std::vector<Lamp> fixtureLamps(std::span<const lightFixtures::Lamp> lamps, const Perspective& view,
                               std::span<const lightFixtures::CastLamp> cast);
/// @return What those lamps are made of and how they burn (Backdrop::fixtures), in the level's order; null:
/// there are none.
std::shared_ptr<const std::vector<FixtureLook>> fixtureLooks(std::span<const lightFixtures::Lamp> lamps);
} // namespace prkos::paint
