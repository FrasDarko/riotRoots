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
#include <cstdint>
#include <functional>

namespace prkos::buildings::detail {
/// An end of a slab is probed this far beyond it for what it joins or what carries it.
inline constexpr double endProbeM = .15;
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

/// @brief What lies at a point, as every building is cast: what a support finds under its slab.
enum class Mass : std::uint8_t {
    Air,       ///< The open: outside every building and the rock.
    Rock,      ///< The surroundings' rock.
    Structure, ///< A building's cast section: a wall, a roof, a tunnel's lining, a slab.
    Cavity,    ///< A space a building keeps free: a room, a tunnel, an open opening.
};
/// @brief What the supports of one platform are placed with.
struct SupportSite {
    const Platform* platform{};
    const PlatformShape* shape{};
    double depthM{};                  ///< Of the slab.
    double ribM{};                    ///< Platform::rib().
    std::span<const Bounds> standing; ///< The cells of the rooms that stand on the slab.
    /// Whether a point lies in something that carries the slab: the rock, other buildings, other slabs;
    /// not the rooms that stand on it. Exact: where the slab needs a support.
    std::function<bool(WorldPoint)> carries;
    /// What lies at a point as the buildings are cast: the faces a support is anchored to, and how deep
    /// a rib may go into one before it reaches a space that must stay free.
    std::function<Mass(WorldPoint)> mass;
    /// The cast sections of the buildings over a box, cut to it: what a rib seated in a building is
    /// blended into.
    std::function<Region(const Bounds&)> structure;
    const Surroundings* around{};
};
/// @return How far behind the gameplay plane a support under a slab `slabDepthM` deep reaches at its ribs
/// (`ribM` wide): what it is seated in must reach as far back, or the support passes behind it.
double supportBackM(double slabDepthM, double ribM);
/// @brief Place the supports of a platform (SupportMode::Auto) and list what it could not anchor.
/// @details A side of a bridge or a cantilever finds its face going down from where the slab leaves it,
/// as the buildings are cast, and stops where that face turns into ground, an opening or nothing. On rock
/// its ribs stay astride the face, and the end G only where its cap stays in the rock. On a building
/// each rib is followed from the slab until it enters the structure (a lower roof under a short wall
/// takes the lower rib), never into a space that must stay free, and is seated a rib width in, so that
/// nothing shows beyond the face but the rib; what runs along the face stays hidden in it or is left
/// out, and the joints are blended into the face by Platform::jointRadiusM in the plane and by the
/// joints' smooth union in depth (SurfaceSettings::joints). `mass` and `structure` count a building
/// only where it reaches as far back as the support (supportBackM()). The steps are described with the
/// placement, in supportPlacement.cpp.
void placeSupports(const SupportSite& site, std::vector<Support>& supports,
                   std::vector<Unsupported>& unsupported);
} // namespace prkos::buildings::detail
