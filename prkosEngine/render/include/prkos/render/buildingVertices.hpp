/// @file
/// @brief The mesh of the buildings as PainterlyRenderer draws it (Backdrop::buildings): lit, and with what
/// has settled on it where it meets the rock.
/// @code
///   const auto mesh = prkos::buildings::extrude(built, style, view);
///   const auto sun = prkos::paint::sunlight(view);
///   auto plain = prkos::paint::buildingVertices(mesh, sun);
///   // with the traces of the contact (made once, on a worker thread):
///   const auto shell = prkos::terrainContact::refineShell(mesh, *contact);
///   auto traced = prkos::paint::buildingVertices(mesh, sun, shell, palette);
/// @endcode
#pragma once
#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/procgen/terrainContact/shell.hpp"
#include "prkos/procgen/terrainPaint/ochre.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <array>
#include <span>
#include <vector>

namespace prkos::paint {
/// @return The mesh in the neutral material (prkos::buildings::neutralColour).
/// @param sun Towards the light (prkos::paint::sunlight).
std::vector<BuildingVertex> buildingVertices(const buildings::Mesh& mesh, const std::array<float, 3>& sun);
/// @return The same with the minerals and the sediment of `shell` on it.
/// @param shell prkos::terrainContact::refineShell() of this mesh.
/// @param palette The rock's: the dust and the minerals have its colours.
std::vector<BuildingVertex> buildingVertices(const buildings::Mesh& mesh, const std::array<float, 3>& sun,
                                             std::span<const terrainContact::ShellVertex> shell,
                                             const terrain::paint::ochre::LinearPalette& palette);
} // namespace prkos::paint
