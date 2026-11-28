#pragma once
/// @file
/// @brief Metric geological boundary and relief fields for a side-view rock formation.
#include "riot/organic.hpp"
#include <future>
#include <memory>
#include <span>

namespace riot::terrain {
struct RockSurface;
struct Strip;

/// @brief Linear RGBA8 texels, stored left to right in rows with world +Y down.
struct RockMap {
    unsigned width{}, height{};
    std::vector<std::uint8_t> rgba;
    bool operator==(const RockMap&) const = default;
};

/// @brief Immutable after publication. Both grids share the padded world bounds in metres.
/// @details Boundary R encodes solid-positive signed distance over ±4 m. G, B and A encode
/// unsigned distances to walking lines, exterior edges and openings, saturated at 4 m.
/// Relief RGBA stores plane height, mineral blend, fracture occlusion and bedding angle.
/// Joint height and occlusion depend on both adjacent sites. Walking distance suppresses fine crest splits.
/// The approved source defines collision and the maximum paint mask. The contour stage may
/// inset the painted edge locally where a joint meets an exposed shoulder or opening.
struct RockField {
    organic::Bounds bounds{};
    RockMap boundary, relief;
    bool operator==(const RockField&) const = default;
};

/// @brief Owner-local field recipe. Visible renderers resolve it through the shared material worker.
/// @details The construction snapshot owns its inputs. Concurrent readers share the same deferred
/// result, which lives until the last recipe owner unloads. GPU eviction leaves this CPU cache intact.
class RockBake {
public:
    /// @brief Retain the approved source and copy the borrowed profiles and strips before returning.
    /// @pre rock is non-null and its strips, profiles and stable seed describe the same formation revision.
    RockBake(std::shared_ptr<const RockSurface> rock, std::span<const organic::Ring* const> walks,
             std::span<const Strip> strips, bool stem, std::uint32_t seed);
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
/// @return Owned CPU grids. The fine grid is bounded to 1024 per axis and the boundary grid to 256.
/// Empty geometry returns empty maps. No input is modified.
RockField segmentRock(const RockSurface& rock, std::span<const organic::Ring* const> walks,
                      std::span<const Strip> strips, bool stem, std::uint32_t seed);
} // namespace riot::terrain
