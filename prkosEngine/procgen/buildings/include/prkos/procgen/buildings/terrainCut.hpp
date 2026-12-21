/// @file
/// @brief The rock buildings take, as a field a renderer samples: for every point of the level near a
/// building, how far it lies inside the cut and how far back the cut reaches there.
/// @details A building set into the terrain takes the rock of its envelope (Building::cut): T = T0 - (E u
/// O u P), with real depth. The rock is cut back to each part of the envelope less its contact
/// (CutPart::contactM: Style::contactM, a quarter of a slab's thickness at most), so that the rock covers
/// the outer edge of the shell where the two meet (the rounded edge of profile E disappears into it): along
/// the stretches of the edge the rock lies against (CutPart::covered), and right up to it elsewhere, but
/// never nearer than `clearM` to the spaces the building keeps free: its hollows, its tunnels' space and
/// its open openings. So the contact never fills a passage or moves a floor.
///
/// The field holds, per texel, the signed distance to the edge of what is cut and to the edge of the
/// envelope (negative inside, so a renderer interpolates smooth edges at any zoom) and how far back from the
/// buildings' front the envelope reaches (the deepest part there). A renderer takes a point of the rock off
/// where its distance to the cut is negative and it lies less deep than that: the rock in front of the
/// building and inside its envelope goes, the rock behind it stays. Between the two edges lies the contact:
/// the rock there covers the building. The terrain itself is not touched: the field is made again from the
/// buildings whenever they change.
///
/// @code
///   const auto built = prkos::buildings::generate(rooms, style, {}, ground, tunnels, platforms, around);
///   const auto field = prkos::buildings::cutField(built, style);
///   if (!field.empty()) {
///       float d = field.distance[0];   // metres: < 0 inside the cut
///       float e = field.envelope[0];   // metres: < 0 inside the envelope (the contact where d >= 0)
///       float back = field.depth[0];   // metres behind the front, where it is cut
///   }
/// @endcode
#pragma once
#include "prkos/procgen/buildings/buildings.hpp"
#include <memory>
#include <span>
#include <vector>

namespace prkos::buildings {
/// The cut keeps at least this far from the spaces a building keeps free, metres.
inline constexpr double clearM = .04;

/// @brief The rock buildings take, sampled on a grid in the level's plane.
struct CutField {
    /// Where the centre of texel (0, 0) lies, level metres; texel (i, j) lies at origin + (i, j) / perMetre.
    /// The texels lie on the level's lattice at that spacing (origin * perMetre is whole), wherever the
    /// buildings are.
    WorldPoint origin{};
    double perMetre{}; ///< Texels per metre.
    int width{}, height{};
    /// Per texel, row by row: the signed distance to the edge of what is cut, metres, negative inside;
    /// clamped to +-`bandM` (further away, the sign alone is right).
    std::vector<float> distance;
    /// Per texel: the signed distance to the edge of the envelope, as `distance`. Where `distance` is not
    /// negative and this is, the rock covers the building's edge.
    std::vector<float> envelope;
    /// Per texel: how far back from the buildings' front the envelope reaches, metres; 0 outside it.
    std::vector<float> depth;
    double bandM{}; ///< How far from the edge the distance is exact.
    /// @return Whether it covers nothing.
    bool empty() const {
        return width == 0 || height == 0;
    }
    /// @return The distance at a point of the level, interpolated between the texels; `bandM` off the grid.
    double distanceAt(WorldPoint p) const;
    bool operator==(const CutField&) const = default;
};

/// @brief Sample what the buildings that cut the terrain take of it.
/// @param finestPerMetre The most texels per metre; fewer when the cut spans so much that `maxTexels`
/// would not hold it: finestPerMetre * 8 / (8 + k) for the least k that fits.
/// @return A field over every building's cut and a margin round it; empty where none cuts the terrain.
/// Pure: the same buildings give the same field. Linear in the texels near the cuts' edges.
CutField cutField(std::span<const Building> buildings, const Style& style, double finestPerMetre = 16,
                  size_t maxTexels = size_t{1} << 21);

/// @brief Samples what buildings take of the rock as cutField() does, sampling again only the buildings whose
/// cut or free spaces are not those of one it sampled the last time: what an editor keeps between edits and
/// while a room is dragged. The field is that of cutField(), bit for bit: each building's share is sampled
/// alone on the level's lattice and the shares are laid together in the same order. A field that grows so
/// large that its spacing steps coarser (or finer again) samples all of them again.
/// @details It keeps a copy of what it read of the buildings of the last call. One per thread.
/// @code
///   prkos::buildings::CutFieldCache cuts;                     // kept with the editor
///   auto field = cuts.field(session.buildings(), style);     // after every edit
/// @endcode
class CutFieldCache {
public:
    CutFieldCache();
    ~CutFieldCache();
    CutFieldCache(CutFieldCache&&) noexcept;
    CutFieldCache& operator=(CutFieldCache&&) noexcept;
    /// @return cutField(buildings, style, finestPerMetre, maxTexels).
    CutField field(std::span<const Building> buildings, const Style& style, double finestPerMetre = 16,
                   size_t maxTexels = size_t{1} << 21);
    /// @return How many buildings the last call sampled; the others it had kept.
    size_t sampled() const {
        return made;
    }
    /// What the field reads of a building: its cut, and the spaces it keeps free (its hollows, its tunnels'
    /// space and its open openings).
    struct Source {
        std::vector<CutPart> cut;
        std::vector<Ring> free;
        bool operator==(const Source&) const = default;
    };
    struct Taken; ///< A building's share of the field.

private:
    struct Kept {
        Source source;
        std::unique_ptr<Taken> taken;
    };
    std::vector<Kept> kept; ///< Of the last call, in its order.
    double keptBand{};
    size_t made{};
};
} // namespace prkos::buildings
