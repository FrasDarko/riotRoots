/// @file
/// @brief Layer 3c of the terrain generator: the strata of the rock.
/// @details Port of `src/strata.js` of the reference (`Rock.strata`). Pure; depends on core.hpp,
/// layout.hpp and trace.hpp. The rock is a cross-bedded sandstone, not a pile of separate parts.
///
/// Model (after the reference images; general for any curves):
///  - Every front rock point has a depth below the top of its owning walkable surface
///    (layout::depthAt) and a BEDDING depth below a smooth datum (the slab tops smoothed: the beds run
///    on continuously where terraces and slab steps are cut into them). Below the cap band the rock
///    is divided by near-horizontal BOUNDING SURFACES into SETS (layout::setAt - the same sets the
///    layout's differential erosion uses, so the visual shelves line up with the eroded tiers).
///  - The top of every set is a hard SHELF BED (a near-horizontal bed `shelf` units thick): the tiers.
///  - Below the shelf, inclined FORESETS: laminae that rise along the flow direction and turn
///    tangentially into the shelf above (x = c + A * (1 - sqrt(v)), v = 0 at the top of the set, 1 at
///    its bottom; A = set height / tan(dip)). Laminae are grouped into beds `spacing` units apart;
///    their width varies with noise.
///  - Differential erosion: beds come in pairs; the hard bed of a pair stands out as a RIB, the soft
///    one stays at the eroded face of the rock. A rib narrows towards the shelf above (it merges into
///    it instead of ending square) and swells / pinches along its length. Hard beds protrude by
///    `protrude` units.
///
/// The beds are traced as polygons (the hard ones, cut by the body's holes) and become thin prisms in
/// front of the body: their lit upper edges, shadows and rounded faces give the layered structure.
/// They are visual only - the collision comes from the layout.
///
/// @code
///   using namespace prkos::terrain;
///   const strata::Model M(L);                                   // L must outlive M
///   double bedding = 0;
///   const double depth = layout::depthAt(L, x, y, &bedding);
///   if (const auto bed = M.sample(x, y, depth, layout::CAP_BAND, bedding); bed && bed->hard) {
///       // (x, y) lies in a hard bed: a shelf, or the rib of a foreset pair
///   }
///
///   // The hard beds of the body as polygons, one entry per bed:
///   const auto beds = strata::beds(L, M, {.band = layout::CAP_BAND, .holes = bodyHoleOutlines});
/// @endcode
#pragma once
#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/layout.hpp"

#include <array>
#include <optional>
#include <span>
#include <vector>

namespace prkos::terrain::strata {
/// @brief Parameters of the bed model (`Rock.strata.DEFAULTS`).
/// @details Set height, shelf thickness and rib share balance horizontal and diagonal edges like the
/// reference images.
struct Options {
    double dip = 38;         ///< Mean dip of the foresets, degrees.
    double spacing = 22;     ///< Horizontal spacing of the foreset beds (a hard and a soft bed = 2 spacings).
    double warp = 0.45;      ///< Variation of the bed position, in beds.
    double hardShare = 0.45; ///< Share of the bed pairs whose hard bed stands out as a rib.
    double ribWidth = 0.62;  ///< Width of a rib as a share of its bed pair, in the middle of the set.
    /// Protrusion of a hard foreset bed, world units `[lo, hi]`: nearly flush, the beds are bands in
    /// the surface of the rock (their rounded front faces and the volume of the rock), not shelves
    /// stuck onto it - a larger protrusion gives every bed a lit top face and a shadow line (thin
    /// bright scratches across the rock).
    std::array<double, 2> protrude{0.3, 0.8};
    std::array<double, 2> shelfProtrude{0.4, 1}; ///< Protrusion of a shelf bed, world units `[lo, hi]`.
};
inline constexpr Options DEFAULTS{};

/// @brief What a bed is.
enum class Kind {
    Shelf,  ///< `'shelf'`: the hard near-horizontal bed at the top of a set.
    Foreset ///< `'foreset'`: an inclined bed below the shelf.
};

/// @brief The bed at a point of the body.
/// @details Two samples belong to the same bed when `kind`, `set` and `bed` are equal (the `key` of
/// the reference: `'s' + set` for a shelf, `'f' + set + ':' + bed` for a foreset).
struct Sample {
    int set{}; ///< Index of the set, 0 = the first one below the cap band.
    Kind kind{};
    double bed{-1};    ///< Index of the bed pair within the set (an integer value); -1 for a shelf.
    bool hard{};       ///< The bed stands out: every shelf, and the rib of a hard foreset pair.
    double protrude{}; ///< How far the bed stands out of the body, world units; 0 when not hard.
};

/// @brief The bed field of a layout (`Rock.strata.model`).
/// @details Immutable after construction and without hidden state: `sample` may be called from
/// several threads. Borrows the layout, which must outlive the model.
class Model {
public:
    explicit Model(const layout::Layout& L, const Options& opts = {});

    /// @brief The bed at the point (x, y).
    /// @param depth Depth of the point below the top of its surface (layout::depthAt); NaN outside the
    /// front rock.
    /// @param band0 The cap band: there are no beds above it.
    /// @param bdepth Bedding depth of the point (the second result of layout::depthAt). Pass `depth`
    /// again when there is none.
    /// @return Empty above the cap band and outside the rock.
    std::optional<Sample> sample(double x, double y, double depth, double band0, double bdepth) const;

    /// @return The parameters the model was built with (`M.P`).
    const Options& options() const {
        return P;
    }

private:
    const layout::Layout* L;
    Options P;
    double seed; ///< The layout's seed.
    double sgn;  ///< +1: the laminae rise to the right (a negative flow angle), -1: to the left.
    double cot;  ///< 1 / tan(dip).
};

/// @brief Options of beds. A zero `grid`, `steps` or `eps` means "use the default", as in the reference.
struct BedsOptions {
    double band{};                 ///< The cap band: only the body below it has beds.
    std::span<const Ring> holes{}; ///< Outlines of the body's holes: the beds are cut by them.
    double grid = 2.5;             ///< Spacing of the traced node grid, world units.
    int steps = 4;                 ///< Bisection steps per outline vertex.
    double eps = 0.5;              ///< Tolerance of the simplification of the outlines.
};

/// @brief One hard bed of the body as polygons.
struct Bed {
    Kind kind{};
    int set{};         ///< See Sample::set.
    double bed{-1};    ///< See Sample::bed.
    double protrude{}; ///< See Sample::protrude.
    Rings rings;       ///< Even-odd: outlines and their holes.
};

/// @brief The hard beds of the body (depth >= band) as polygons, one entry per bed.
/// @details Shelves and foresets are traced apart (they touch; beds of one kind are separated by
/// soft beds by construction). Fragments smaller than 40 square units are dropped.
/// @return The beds in the order in which their first ring was traced. Empty for a layout without
/// surfaces (the reference fails there).
std::vector<Bed> beds(const layout::Layout& L, const Model& M, const BedsOptions& opts);

/// @brief Drop the hole rings (area <= 0) that lie in no outline of the list.
/// @details Even-odd, such a hole would be filled: a floating sliver.
Rings nestedOnly(const Rings& rings);
} // namespace prkos::terrain::strata
