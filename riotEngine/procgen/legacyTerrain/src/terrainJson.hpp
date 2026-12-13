#pragma once
/// @file
/// @brief Internal terrain v1 document reader shared by the land and geological inspectors.
#include "riot/procgen/legacyTerrain/terrain.hpp"
#include <nlohmann/json_fwd.hpp>

namespace riot::legacyTerrain::detail {
/// @brief Read one on-disk JSON snapshot. A read or parse failure throws before any geometry is published.
nlohmann::json readTerrainJson(const std::filesystem::path& file);
/// @brief Decode authored routes and reservations from a borrowed snapshot, with exact IDs and route order.
/// @return Owned metric input independent of the lifetime of the JSON.
Document terrainDocument(const nlohmann::json& snapshot);
} // namespace riot::legacyTerrain::detail
