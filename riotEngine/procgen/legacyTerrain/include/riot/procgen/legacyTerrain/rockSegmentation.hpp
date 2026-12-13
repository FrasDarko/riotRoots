#pragma once
/// @file
/// @brief Metric geological boundary and relief fields for a side-view rock formation.
#include "riot/geometry/shapes.hpp"
#include <array>
#include <future>
#include <memory>
#include <span>

namespace riot::legacyTerrain {
struct RockSurface;
struct Strip;

/// @brief Linear RGBA8 texels, stored left to right in rows with world +Y down.
struct RockMap {
    unsigned width{}, height{};
    std::vector<std::uint8_t> rgba;
    bool operator==(const RockMap&) const = default;
};

/// @brief One vertex of a visual plate in metres from the padded field's top left.
/// @details +X right, +Y down, +Z toward the viewer. The XY projection may overlap another plate.
struct PlatePoint {
    float x{}, y{}, z{};
    bool operator==(const PlatePoint&) const = default;
};

/// @brief Top, chipped bevel and exposed fracture side of a solid sandstone plate.
enum class PlateFace : std::uint8_t { Top, Bevel, Wall };

/// @brief A planar triangle retained by the owner. A plate may bend slightly across adjacent triangles.
struct RockFacet {
    std::array<PlatePoint, 3> points;
    float mineral{}, angleRad{}; ///< Material blend and local undirected bedding orientation.
    PlateFace face{};
    bool operator==(const RockFacet&) const = default;
};

/// @brief Immutable owner-local polygon facets and their orthographic material projection.
/// @details Boundary R encodes solid-positive signed distance over ±4 m. G, B and A encode
/// unsigned distances to walking lines, exterior edges and openings, saturated at 4 m.
/// Relief RGBA stores visible Z over 0–2 m, mineral, contact occlusion and shared bearing weight.
/// Surface RGBA stores the signed XY normal remapped to [0,1] and fracture exposure. Near a walk, A
/// encodes the cap thickness limit (0–0.5 m in [0,0.25]). At depth it encodes 0–16 m below
/// the local solid roof in [0.25,1], with a transition beyond the cap. The three maps share the padded world
/// bounds. Source contours alone govern gameplay. Painted cuts are confined to exposed rock.
struct RockField {
    organic::Bounds bounds{};
    RockMap boundary, relief, surface;
    std::vector<RockFacet> facets;
    bool operator==(const RockField&) const = default;
};

/// @brief Owner-local field recipe. Visible renderers resolve it through the shared material worker.
/// @details The construction snapshot owns its inputs. Concurrent readers share the same deferred
/// result, which lives until the last recipe owner unloads. GPU eviction leaves this CPU cache intact.
class RockBake {
public:
    /// @brief Retain the approved source and copy the borrowed profiles, contacts and strips before
    /// returning.
    /// @pre rock is non-null and its strips, profiles and stable seed describe the same formation revision.
    RockBake(std::shared_ptr<const RockSurface> rock, std::span<const organic::Ring* const> walks,
             std::span<const Strip> strips, bool stem, std::uint32_t seed,
             std::span<const organic::Ring> contacts = {});
    /// @return Padded metric sampling bounds, available before any expensive work.
    const organic::Bounds& bounds() const {
        return domain;
    }
    /// @return Cached immutable fields. The first reader performs the bake on its calling thread.
    const RockField& get() const {
        return result.get();
    }

private:
    organic::Bounds domain;
    std::shared_future<RockField> result;
};

/// @brief Bake signed contour distance and warped two-level Voronoi relief on a local edit.
/// @param rock Approved closed exterior, holes and finite metric bounds.
/// @param walks Borrowed open walking profiles for this owner.
/// @param strips G8 sections identifying exposed undersides of open arches.
/// @param stem Use a shaft-aligned bedding frame through a stem, or dipping strata through a bank.
/// @param seed Stable formation-local variation. No camera, editor or clock dependency.
/// @param contacts Open receiver polylines in world metres shared by touching rock owners.
/// @return Owned polygon facets and CPU grids. The fine grid is bounded to 1536 per axis and the boundary
/// grid to 256. Empty geometry returns empty maps. No input is modified.
RockField segmentRock(const RockSurface& rock, std::span<const organic::Ring* const> walks,
                      std::span<const Strip> strips, bool stem, std::uint32_t seed,
                      std::span<const organic::Ring> contacts = {});
} // namespace riot::legacyTerrain
