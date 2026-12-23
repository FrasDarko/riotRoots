// The optional terrain.terrainDetail section of a level.
#pragma once
#include "prkos/procgen/terrain/finish.hpp"
#include <nlohmann/json_fwd.hpp>
namespace prkos {
terrain::Finish readFinish(const nlohmann::json& record);
nlohmann::json saveFinish(const terrain::Finish& finish);
} // namespace prkos
