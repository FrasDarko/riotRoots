/// @file
/// @brief Internal: the lamps of a level file, `lightFixturesV1`.
#pragma once
#include "prkos/procgen/lightFixtures/lamp.hpp"

#include <nlohmann/json_fwd.hpp>
#include <vector>

namespace prkos {
/// @return `{"lamps": [...]}`, every value of every lamp spelled out, so that a later default changes no
/// lamp.
nlohmann::json fixturesJson(const std::vector<lightFixtures::Lamp>& lamps);
/// Throws std::invalid_argument on a lamp of a kind or a generator this version does not know.
std::vector<lightFixtures::Lamp> fixturesFrom(const nlohmann::json& block);
} // namespace prkos
