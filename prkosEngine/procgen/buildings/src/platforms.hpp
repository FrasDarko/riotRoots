/// @file
/// @brief Internal to the buildings module: the exact slab of a platform, its cast, and the supports placed
/// under it.
/// @details A platform's slab lies under its drawn line, Platform::thicknessM thick square to each
/// segment; its underside's segments meet in mitres. An end that reaches something (a room's structure, a
/// tunnel's, another slab or the rock) is drawn on a little into it, so that the two join; a free end is
/// cut off square. The cast keeps the drawn line exactly, rounds the underside's bends concentric with
/// the line (convex) or twice as wide (concave), and the lower corner of a free end by
/// Platform::endRoundingM.
#pragma once
#include "prkos/procgen/buildings/buildings.hpp"
#include "tunnels.hpp"
#include <functional>

namespace prkos::buildings::detail {
/// @brief One platform, exact and cast.
struct PlatformShape {
    Ring top;                        ///< The drawn line, left to right; empty for a platform with no length.
    Ring bottom;                     ///< Its underside, exact, left to right, ends drawn on as the slab's.
    bool joinedStart{}, joinedEnd{}; ///< Its left and right end reach something.
    Region slab;                     ///< Exact, labelled 0.
    Region cast;                     ///< Labelled sectionLabel(false, top, owner).
    Bounds box{};                    ///< Of `slab`.
};
/// @return The drawn line of a platform, left to right, points closer than a micrometre merged.
Ring platformLine(const Platform& platform);
/// @return The slab under `top` (left to right) `thickness` thick, its ends square, exact.
Region slabUnder(std::span<const WorldPoint> top, double thickness);
/// @param owner The section label's owner of its cast edges (sectionLabel()).
/// @param reaches Whether a point lies in something an end of the slab joins.
PlatformShape platformShape(const Platform& platform, size_t owner,
                            const std::function<bool(WorldPoint)>& reaches);

/// @brief What the supports of one platform are placed with.
struct SupportSite {
    const Platform* platform{};
    const PlatformShape* shape{};
    double depthM{};                  ///< Of the slab.
    double ribM{};                    ///< Platform::rib().
    std::span<const Bounds> standing; ///< The cells of the rooms that stand on the slab.
    /// Whether a point lies in something that carries the slab: the rock, other buildings, other slabs;
    /// not the rooms that stand on it.
    std::function<bool(WorldPoint)> carries;
    const Surroundings* around{};
};
/// @brief Place the supports of a platform (SupportMode::Auto) and list what it could not anchor.
void placeSupports(const SupportSite& site, std::vector<Support>& supports,
                   std::vector<Unsupported>& unsupported);
} // namespace prkos::buildings::detail
