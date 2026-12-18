/// @file
/// @brief Internal to the buildings module: the exact slab of a platform, its cast, and the supports placed
/// under it.
/// @details A platform's slab lies under its drawn line, Platform::thicknessM thick square to each
/// segment; its underside's segments meet in mitres. An end that reaches something (a room's structure, a
/// tunnel's, another slab or the rock) is drawn on a little into it, so that the two join; a free end is
/// cut off square. The cast keeps the drawn line exactly, rounds the underside's bends concentric with
/// the line (convex) or twice as wide (concave), and the lower corner of a free end by
/// Platform::endRoundingM. A joined end of the cast runs on into what it joins as that is cast
/// (castInto()), so that no end face of the slab shows where the structure it joins is rounded away.
#pragma once
#include "prkos/procgen/buildings/buildings.hpp"
#include "tunnels.hpp"
#include <functional>

namespace prkos::buildings::detail {
/// @brief One platform, exact and cast.
struct PlatformShape {
    Ring top;    ///< The drawn line, left to right; empty for a platform with no length.
    Ring bottom; ///< Its underside, exact, left to right, ends drawn on as the slab's.
    Ring joined; ///< The top with its joined ends drawn on: what `slab` and `cast` lie under.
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
/// @brief The cast of a slab joined to what `mass` casts. A joined end runs on into `mass`, square to its
/// line, until the whole end lies in it, so no end face is left where the structure is rounded away; where
/// the structure is rounded away under the drawn end (a slab leaving a rounded corner), the notch is
/// filled up to the line square down from the drawn end, so only the joint is rounded there.
/// @param open The spaces that must stay free (hollows, tunnels, open openings): nothing is filled in
/// them, and an end that would cross one stays where it was drawn on.
/// @return The shape's cast where neither is needed or the mass lies further than a few metres.
Region castInto(const PlatformShape& shape, const Platform& platform, size_t owner, const Region& mass,
                const Region& open);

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
