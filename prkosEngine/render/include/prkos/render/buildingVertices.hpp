/// @file
/// @brief The mesh of the buildings as PainterlyRenderer draws it (Backdrop::buildings): where it lies, how
/// it is turned, how much light gets there, and what has settled on it where it meets the rock. Its colours
/// and its light are the shader's (Backdrop::buildingMaterial), so a change of either makes no new vertices.
/// @code
///   const auto mesh = prkos::buildings::extrude(built, style, view);
///   auto plain = prkos::paint::buildingVertices(mesh);
///   // with the traces of the contact (made once, on a worker thread):
///   auto traced = prkos::paint::buildingVertices(mesh, prkos::terrainContact::refineShell(mesh, *contact));
/// @endcode
#pragma once
#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/procgen/terrainContact/shell.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <memory>
#include <span>
#include <vector>

namespace prkos::paint {
/// @return The mesh with nothing settled on it.
std::vector<BuildingVertex> buildingVertices(const buildings::Mesh& mesh);
/// @return Its glass (Backdrop::glass), or null when it has none.
std::shared_ptr<const std::vector<BuildingVertex>> glassVertices(const buildings::Mesh& mesh);
/// @return The same with the minerals and the sediment of `shell` on it.
/// @param shell prkos::terrainContact::refineShell() of this mesh.
std::vector<BuildingVertex> buildingVertices(const buildings::Mesh& mesh,
                                             std::span<const terrainContact::ShellVertex> shell);
/// @brief What of the fittings (prkos::buildings::Fitting) is drawn, for inspecting their shape.
enum class FittingView {
    All,
    WithoutGlass, ///< Only what holds the glass.
    OneStuff      ///< Glass as if it were metal.
};
/// @brief Leave only that of the fittings in the vertices of a mesh.
void showFittings(std::vector<BuildingVertex>& vertices, FittingView view);
} // namespace prkos::paint
