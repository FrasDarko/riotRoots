/// @file
/// @brief Internal to the buildings module: the exact slab of a platform, its cast, and the supports placed
/// under it.
/// @details A platform's slab lies under its drawn line, Platform::thicknessM thick square to each
/// segment; its underside's segments meet in mitres. An end that reaches something (a room's structure, a
/// tunnel's, another slab or the rock) is drawn on a little into it, so that the two join, and no further
/// than its whole end section still lies in what it joins (an end drawn on through a thin deck would show
/// on its far side); a free end is cut off square. The cast keeps the drawn line exactly, rounds the
/// underside's bends concentric with the line (convex) or twice as wide (concave), and the lower corner of a
/// free end by Platform::endRoundingM. A joined end of the cast runs on into what it joins as that is cast
/// (castInto()), so that no end face of the slab shows where the structure it joins is rounded away, and
/// stops short of a space kept free behind it. The crossings of the slab with what it is cast with are
/// rounded by fillet(): by Platform::jointRadiusM under the slab and where a face rises from its top, by
/// half of that between the tops of two slabs. Set into the rock, a slab also takes what stands on its ends
/// lower than a character (landing()).
#pragma once
#include "prkos/procgen/buildings/buildings.hpp"
#include "tunnels.hpp"
#include <cstdint>
#include <functional>
#include <optional>

namespace prkos::buildings::detail {
/// An end of a slab is probed this far beyond it for what it joins or what carries it.
inline constexpr double endProbeM = .15;
/// A slab is carried where something lies this close under its underside.
inline constexpr double bearingM = .3;
/// The foot of a column stands on a slab where it lies this near the slab's drawn line.
inline constexpr double loadNearM = .75;
/// The supports under a building are cast this many times as wide as those under a slab: it is that much
/// more to carry.
inline constexpr double buildingRibs = 1.8;
/// The underside of a building is followed in steps this long, this far inside it, to where its cast rounds
/// a corner away; a stretch shorter than `shortestUndersideM` gets no supports of its own.
inline constexpr double undersideProbeM = .1, shortestUndersideM = 2;
/// A building is carried where the ground or another structure lies this near under it.
inline constexpr double buildingHeldWithinM = 1.5;
/// A support keeps this far from the ribs of the supports placed before it.
inline constexpr double supportClearM = .2;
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
/// line, until the whole end lies in it, so no end face is left where the structure is rounded away; one
/// that would show in a space kept free behind a wall cast thinner than drawn stops inside the wall; where
/// the structure is rounded away under the drawn end (a slab leaving a rounded corner), the notch is
/// filled up to the line square down from the drawn end, so only the joint is rounded there.
/// @param open The spaces that must stay free (hollows, tunnels, open openings): nothing is filled in
/// them, and an end that would cross one stays where it was drawn on.
/// @return The shape's cast where neither is needed or the mass lies further than a few metres.
Region castInto(const PlatformShape& shape, const Platform& platform, size_t owner, const Region& mass,
                const Region& open);

/// Rock standing on the end of a slab is cleared where it is lower than this, metres (a little more than a
/// character): higher, it is the cliff the slab runs into.
inline constexpr double looseRockM = 2;
/// @brief The rock that stands on the ends of a slab set into it, above its top: what the slab takes besides
/// its own place, so that its end lies open on the ledge it joins and no stump of the ledge is left on it.
struct Landing {
    Region exact; ///< Up to the drawn ends: gameplay.
    Region cast;  ///< Up to the ends as they are drawn on into the rock: for the eye.
};
/// @brief Find what stands on the ends of a slab. From each joined end inwards, as far as the slab lies in
/// the rock without a break, the rock over its top where that is lower than looseRockM; and past the end,
/// at its level, a stump no wider than a metre with nothing behind it higher than a step. Nothing where no
/// rock stands over the top (a slab laid level with a ledge). A ledge that goes on past the end stays, and so
/// does everything where the rock over the end is a cliff.
/// @param rock Whether a point lies in the rock and in no room or tunnel.
Landing landing(const PlatformShape& shape, const std::function<bool(WorldPoint)>& rock);

/// @brief What lies at a point, as every building is cast: what a support finds under its slab.
enum class Mass : std::uint8_t {
    Air,       ///< The open: outside every building and the rock.
    Rock,      ///< The surroundings' rock.
    Structure, ///< A building's cast section: a wall, a roof, a tunnel's lining, a slab.
    Cavity,    ///< A space a building keeps free: a room, a tunnel, an open opening.
};
/// @brief What the supports of one platform, or of one stretch of a building's underside, are placed with.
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
    /// Which building's cast section lies at a point, of those `mass` counts as structure: into generate()'s
    /// result. None in the open, in the rock and in a space kept free.
    std::function<std::optional<size_t>(WorldPoint)> holder;
    /// The cast sections of the buildings over a box, cut to it: what a rib seated in a building is
    /// blended into.
    std::function<Region(const Bounds&)> structure;
    /// The same sections whole, those that touch a box: where a column looks for the top it stands on.
    std::function<std::vector<const Region*>(const Bounds&)> sections;
    const Surroundings* around{};
    /// Where the columns that stand on this slab bear on it, along x: a column of its own goes under each
    /// where it can, so that a load runs straight down.
    std::span<const double> loads{};
    /// Whether a point lies in a support placed before, of any slab or building, or close beside one: a
    /// new support keeps clear of those, so that no two cross. None: no other supports.
    std::function<bool(WorldPoint)> occupied{};
    /// It is carried where something lies this near under it. A slab: within its bearing; a building:
    /// further, so that one standing on uneven ground gets no supports for the hollows under it.
    double heldWithinM = bearingM;
    /// The revision of the rock round a box (Support::rockRevision): of the terrain and of what the
    /// buildings cut out of it there. None: the surroundings' revision.
    std::function<std::uint64_t(const Bounds&)> rockKey{};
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
/// only where it reaches as far back as the support (supportBackM()). What no face holds stands on
/// columns: the row of them that carries the stretch for the least height in all, each with a crown about
/// one and a half times as wide as it is tall, under the `loads` where it can and clear of what is
/// `occupied`. A column stands on the first thing under its axis that carries it: on the ground with the
/// ribs of its foot as long as the rock buries them; on the top of a structure (`holder` says which:
/// Support::standsOn) with no such ribs, its trunk widened into that top as far as the top goes on either
/// side (treeGraph() on a StandingSurface), or not at all where the top leaves its footprint no room. The
/// steps are described with the placement, in supportPlacement.cpp.
void placeSupports(const SupportSite& site, std::vector<Support>& supports,
                   std::vector<Unsupported>& unsupported);
} // namespace prkos::buildings::detail
