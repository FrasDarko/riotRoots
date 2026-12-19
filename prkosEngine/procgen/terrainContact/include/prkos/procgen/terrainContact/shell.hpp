/// @file
/// @brief The minerals and the sediment a building takes where it meets the rock, laid on its mesh.
/// @details The mesh (prkos::buildings::extrude) keeps its shape, its normals and its order: where
/// something has settled its triangles are only cut finer, so that the corners can carry it, and each new
/// corner remembers where in its triangle it lies. A triangle with nothing near stays as it is, so without
/// contacts the list is the mesh.
///
/// Two triangles that share an edge cut it at the same points, whatever else they are cut at: no crack
/// opens between them.
///
/// Inside a building there is nothing but along the rim of an open entrance: within 20 cm of where the rock
/// meets it, minerals only (nothing feeds sediment in under a lintel). A support takes minerals within 18 cm
/// of its anchor in the rock.
///
/// @code
///   for (const auto& v : terrainContact::refineShell(mesh, contact)) {
///       const auto* corner = &mesh.vertices[v.triangle];  // and the two after it
///       // light = weights[0] * lightness(corner[0], sun) + ...; albedo = settled(concrete, v.minerals, ...)
///   }
/// @endcode
#pragma once
#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/procgen/terrainContact/terrainContact.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace prkos::terrainContact {
/// @brief A corner of a triangle of the refined mesh: three to a triangle, in the order to draw them.
struct ShellVertex {
    float x{}, y{}, depth{};        ///< As prkos::buildings::MeshVertex.
    std::uint32_t triangle{};       ///< The first corner of the mesh's triangle it lies in.
    std::array<float, 3> weights{}; ///< Of that triangle's corners there.
    float minerals{}, sediment{};   ///< M and S, 0..1.
    bool operator==(const ShellVertex&) const = default;
};
/// @return The mesh with what has settled on it. Pure.
std::vector<ShellVertex> refineShell(const buildings::Mesh& mesh, const TerrainContact& contact);
} // namespace prkos::terrainContact
