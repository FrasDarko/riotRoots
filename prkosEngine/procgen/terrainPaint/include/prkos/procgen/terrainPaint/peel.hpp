/// @file
/// @brief The peeled rock of the OchreV1 look: where the outer layer of the rock has broken away, with a
/// broken edge on one side, a recessed floor and a soft transition on the other.
/// @details Two steps, so that nothing is searched per frame, tile or pixel:
/// - grow() decides once per terrain where rock was lost and traces the outlines (Field). Candidates lie on
///   lattices of the level's world, one per cell and class of size (KINDS); each is kept by a chance that
///   rises near the edges of plates, cracks, openings and layer boundaries and in soft rock (likelihood());
///   the kept ones become irregular shapes along the layers, with smaller breaks at their rim, islands of
///   whole rock inside and crumbs beside them; shapes that overlap become one patch.
/// - reliefAt() gives the relief and the masks at a point of a patch from its signed distance d to the
///   outline: how much of the layer is gone (`cut`), the edge that lifts before it breaks off (`lip`) and the
///   height (outwards, metres) with its slopes. The painter turns the slopes into the normal, so the light
///   shapes the edge; nothing is painted as a shadow and no geometry moves.
///
/// Along the outline 30 % of the edge is lifted, 40 % broken off sharply and 30 % fades out softly, by the
/// length along the outline from a point that depends only on the patch. The outlines do not depend on the
/// palette, the light, the zoom or the tiles; the same Field serves all of them.
/// Lengths are metres of the level's world unless a name says units; the height is positive outwards.
///
/// @code
///   using namespace prkos::terrain::paint;
///   const peel::Site body{.key = 1, .faces = {front}, .within = {}, .crack = {}};   // rings, units
///   const peel::Field field = peel::grow({.worldSeed = 7, .noiseSeed = scene.noiseSeed, .amount = 0.2,
///                                         .bedding = &scene.bedding, .frame = frame}, {&body, 1});
///   for (const peel::Patch& patch : field.patches) {
///       const peel::Relief r = peel::reliefAt(patch, 0.01, 0.5, 1 / 58.5);    // 1 cm inside its outline
///       // r.cut 0..1, r.height < 0: below the rock around it
///   }
/// @endcode
#pragma once
#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/finish.hpp"
#include "prkos/procgen/terrain/visual.hpp"
#include "prkos/procgen/terrain/visualField.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace prkos::terrain::paint::peel {
/// @brief A class of size: its length along the long axis, the cell of its lattice and its depth, metres.
struct Kind {
    std::array<double, 2> lengthM;
    double cellM;
    std::array<double, 2> depthM;
};
/// Crumbling, local peeling and delamination. The cells give 60, 30 and 10 % of the candidates by number.
inline constexpr std::array<Kind, 3> KINDS{{{{0.03, 0.15}, 0.28, {0.002, 0.008}},
                                            {{0.15, 0.60}, 0.40, {0.010, 0.025}},
                                            {{0.60, 2.50}, 0.69, {0.015, 0.040}}}};
/// The one factor of the chance of every candidate, set so that 3 to 6 % of the rock is bare at the default
/// amount (0.20) over the seeds 0 to 19 of the test world.
inline constexpr double GAIN = 0.18;
/// The default of VisualParamsV2::peel, at which GAIN holds.
inline constexpr double amountOfGain = 0.20;

/// @brief Where a point lies, for the chance that rock breaks off there; a distance nobody knows is 1e9.
struct Surroundings {
    double plateM = 1e9; ///< To the edge of a visible plate, metres.
    double crackM = 1e9; ///< To a crack (the joint of two neighbouring plates), metres.
    double holeM = 1e9;  ///< To the outline of an opening, metres.
    double bedM = 1e9;   ///< To a boundary between layers, metres.
    double hardness = 1; ///< Hardness of the rock, 0..1.
};
/// @return How likely rock breaks off there, 0.15..1: the strongest of its surroundings, not their sum.
double likelihood(const Surroundings& at);

/// @brief A crack near a point: how far, and its direction (unit vector).
struct Crack {
    double distanceM = 1e9;
    std::array<double, 2> along{1, 0};
};
/// @brief One surface of the rock: faces at one depth or stacked on each other that share the field.
/// @details The polygons are in generator units of the scene and must live during grow() only.
struct Site {
    std::uint32_t key{}; ///< The stable identity of the surface (not an index into what is drawn).
    /// The front polygons (even-odd each): outer rings with a positive core::ringArea are edges of plates,
    /// the others outlines of openings.
    std::vector<const Rings*> faces;
    /// When not empty: only points inside one of these rings (units) can be seen.
    std::vector<const Ring*> within;
    /// The nearest crack at a point (units); empty: none known.
    std::function<Crack(double, double)> crack;
};
/// @brief What grow() needs besides the surfaces.
struct Input {
    std::uint32_t worldSeed{}; ///< The level's seed.
    std::uint32_t noiseSeed{}; ///< Its noise (scene::Scene::noiseSeed), for the hardness of the rock.
    double amount{};           ///< VisualParamsV2::peel, 0..1; 0 = nothing peels.
    double gain = GAIN;
    const visual::Bedding* bedding{};
    visual::WorldFrame frame;
    /// Optional authored spalls join the same union of outlines. Borrowed during grow().
    const Finish* finish{};
    /// Local hardness, bed distance and distance to a plate crack in metres, keyed by the caller.
    std::function<std::array<double, 3>(double, double)> geology{};
};

/// @brief A piece of an outline: from a to b, with the place of its ends along the outline (0..1, from the
/// start and in the direction of the patch; not wrapped, so `sb - sa` is its share of the outline).
struct Edge {
    float ax, ay, bx, by; ///< Generator units of the scene.
    float sa, sb;
};
/// @brief One connected piece of bare rock.
struct Patch {
    std::uint32_t site{};                 ///< Site::key.
    int kind{};                           ///< Index into KINDS of the candidate that set its depth.
    bool spall{};                         ///< An authored spall sets the depth of this merged patch.
    double depthM{};                      ///< Depth of its floor.
    double widthM{};                      ///< Width of that candidate.
    double sharpM{}, softM{};             ///< Width of the fall at a sharp and at a soft edge.
    double lipM{}, lipHeightM{};          ///< How far outside the edge lifts, and how high.
    double outlineM{};                    ///< Length of its longest outline.
    std::array<double, 4> bbox{};         ///< Of the outlines, units: x0, y0, x1, y1.
    std::vector<Ring> rings;              ///< Units: the outer outline, then the islands in it.
    std::uint32_t edgeBegin{}, edgeEnd{}; ///< Range in Field::edges.
};
/// @brief Every patch of a terrain. Immutable; safe to share between threads and scenes.
struct Field {
    std::vector<Patch> patches;
    std::vector<Edge> edges;
    /// Candidates kept, by class, before overlapping ones became one patch.
    std::array<int, KINDS.size()> kept{};
    /// @return The bytes it holds.
    std::size_t bytes() const;
};
/// @return The patches of these surfaces. Deterministic, also in the number of threads it uses.
Field grow(const Input& input, std::span<const Site> sites);
/// @return A hash of everything grow() depends on but the cracks, which follow `cracksKey`.
std::uint64_t key(const Input& input, std::span<const Site> sites, std::uint64_t cracksKey);

/// @brief The kinds of edge at a place along an outline; raised + soft + the sharp rest = 1.
struct Rim {
    double raised{}, soft{};
};
/// @return The edge at the place `s` (any number; its fraction counts) along the outline of a patch of this
/// class: crumbling (kind 0) has no lifted edge.
Rim rimAt(int kind, double s);

/// @brief The relief of a patch at a point.
struct Relief {
    double cut{};    ///< Share of the outer layer that is gone, 0..1.
    double lip{};    ///< Share of the lifted edge, 0..1.
    double soft{};   ///< Share of the soft edge there (Rim::soft).
    double height{}; ///< Metres, positive outwards; without the roughness of the floor.
    double across{}; ///< Slope of the height towards the inside of the patch.
    double along{};  ///< Slope along the outline, in its direction.
    double depthM{}; ///< Depth of the patch's floor.
    int kind = -1;   ///< Class of the patch; -1: no patch here.
};
/// @param d Signed distance to the outline, metres, positive inside.
/// @param s Place along the outline of its nearest point (Edge::sa..sb).
/// @param pixelM Size of a pixel, metres (0: exact). An edge narrower than about a pixel and a half is drawn
/// as wide as that with its slope lowered in proportion, details narrower than a pixel fade out.
Relief reliefAt(const Patch& patch, double d, double s, double pixelM);
/// @return How far from the outline reliefAt is neither 0 (outside) nor the plain floor (inside), metres.
std::array<double, 2> reach(const Patch& patch, double pixelM);
/// @return The weight of a patch at this pixel size: patches narrower than a pixel are left out.
double seen(const Patch& patch, double pixelM);

/// @brief The roughness of the floor (metres, added to the height where the layer is gone) and its slopes
/// along x and y.
struct Roughness {
    double height{}, slopeX{}, slopeY{};
};
/// @param bed Where the point lies in the layers; @param pixelM size of a pixel, metres.
Roughness floorAt(const visual::BedSample& bed, double depthM, double pixelM);

/// The steepest slope of the relief that the normal shows.
inline constexpr double maxSlope = 1.25;
} // namespace prkos::terrain::paint::peel
