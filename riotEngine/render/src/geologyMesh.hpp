#pragma once
/// @file
/// @brief Metric paint coordinates and soil deposits for immutable geological sections.
#include "riot/render/painterlyMesh.hpp"
#include "riot/procgen/legacyTerrain/terrain.hpp"
namespace riot::paint {
/// @brief Convert solid and backed intervals, rear relief and locally accumulated soil to paint vertices.
/// @param section Published metric geometry. Through intervals and collision remain unpainted.
/// @param catalog Rock and soil share the same physical tile registration and world phase.
/// @return Disposable section-local vertices, conservative world bounds and ordered material ranges.
Mesh prepareGeology(const legacyTerrain::Mesh& section, const Catalog& catalog);
} // namespace riot::paint
