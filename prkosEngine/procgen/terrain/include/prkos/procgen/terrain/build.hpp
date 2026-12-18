/// @file
/// @brief Layer 3 of the terrain generator: from a layout to the terrain description.
/// @details Port of `Rock.terrain.build` and `walkLines` of `src/terrain.js` of the reference. Pure;
/// depends on every lower layer (layout, trace, ribs, plates, strata) and fills the data model of
/// description.hpp: vector outlines, the 2.5D parts (body, recessed gallery walls, plates), the
/// collision and the walkable lines.
///
/// @code
///   using namespace prkos::terrain;
///   layout::Params params;
///   params.seed = 37;
///   const layout::Layout L = layout::generate(curves, params);     // ~20 ms for 1800 x 600 units
///
///   const Description terrain = build(L);                           // the complete description
///   const Description rough = build(L, previewOptions());           // coarse and fast, while editing
///
///   const Collider collider(terrain);                               // for the game
///   const scene::Scene scene = scene::build(terrain);               // for a renderer
/// @endcode
///
/// `build` keeps no state and reads the layout only: several terrains may be built at the same time
/// on different threads, also from the same layout.
#pragma once
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/plates.hpp"
#include "prkos/procgen/terrain/strata.hpp"
#include "prkos/procgen/terrain/visual.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace prkos::terrain {
/// @brief Options of build (`opts` of `Rock.terrain.build`); the defaults are the reference's.
struct BuildOptions {
    double grid = 2;   ///< Node spacing of the tracing grid, world units. 0 = the default.
    double coarse = 6; ///< Size of a coarse cell of the sparse tracing grid. 0 = the default.
    int refine = 5;    ///< Bisection steps per outline vertex (each halves the error).
    double eps = 0.35; ///< Tolerance of the simplification of the outlines, world units.
    bool walk = true;  ///< Compute the walkable lines (the slowest step; a preview does not need them).
    /// Front rock less than this far below the top of its surface belongs to the cap, not to the body.
    double capBand = layout::CAP_BAND;
    double dTop = 16; ///< Thickness of the walkable cap plates (their top face is `dTop * py` high).
    /// The hard beds of the body as bed prisms (see strata.hpp). Off by default: the body stays one
    /// face, the beds - nearly flush with it - would read as courses of a wall.
    std::optional<strata::Options> strata;
    bool struts = true; ///< false = no frame of ribs: the body and the recess get no openings.
    /// With the older look (layout parameter ribGaps = 0): false = no large windows in the lattice.
    bool windows = true;
    bool bodyPlates = true;                                        ///< false = no body plates (plates::body).
    plates::BodyPlatesTable bodyPlatesStyle = plates::BODY_PLATES; ///< Their style.
    bool groundStrip = true;                          ///< false = no ground strip (plates::ground).
    plates::GroundTable groundStyle = plates::GROUND; ///< Its style.
    /// The oblique projection the parts are built for: the reference's fixed `PROJECTION`, here an
    /// option so that a level can choose how steeply its world is seen (DETERMINISM.md, section 6).
    Projection projection = PROJECTION;
    /// @name The visual procedure (visual.hpp)
    /// @{
    /// Which procedure builds the look of the rock and with what. The default is Legacy (visualVersion 1),
    /// so a build that says nothing about it is the build the generator always made. Version 2 (OchreV1)
    /// takes effect only where visualV2Active says so.
    VisualParamsV2 visual = legacyVisual();
    /// Where the world of this build lies in the level: the level's metres of its top left corner. All
    /// OchreV1 noise is sampled at level metres, `origin + (x, y) / 24`, never at local coordinates, so a
    /// piece and its neighbour agree on a seam (visual::WorldFrame).
    std::array<double, 2> worldOriginM{0, 0};
    /// The persistent identity of every curve given to layout::generate, in that order (the level derives
    /// them from the curves' authored identities: terrainSurfaceId). OchreV1 seeds the details of a curve's
    /// plates from it, so that an edit of another curve leaves them alone. Missing entries count as 0.
    std::vector<std::uint64_t> surfaceIds;
    /// @}
};

/// @brief Counters of what build produced (`terrain.stats` of the reference, without the timing).
struct BuildStats {
    int points{}; ///< Outline points of the body and of all plates.
    int plates{};
    int holes{}, grooves{}; ///< Cuts of the body.
    int beds{};
    int recessHoles{}, recessGrooves{}; ///< Cuts of the recess.
    int activeCells{}, cells{};         ///< Refined / all coarse cells of the tracing grid.
};

/// @brief Build the terrain description of a layout.
/// @param stats If not null, receives the counters.
Description build(const layout::Layout& L, const BuildOptions& opts = {}, BuildStats* stats = nullptr);

/// @return Whether a build with these layout parameters and this visual procedure takes the OchreV1 path:
/// visualVersion 2, the Voronoi ribs (`ribStyle` 2) and rib gaps (`ribGaps` at least 0.5). Everything else
/// is built exactly as it always was.
bool visualV2Active(const layout::Params& params, const VisualParamsV2& visual);

/// @brief The options of a quick, coarse build for immediate feedback while the input changes.
/// @details The values the reference's editor uses while a curve is dragged: a three times coarser
/// grid and no walkable lines. The collision of such a terrain is approximate.
BuildOptions previewOptions();

/// @brief Walkable lines of a collision outline (`walkLines` of the reference).
/// @details Up-facing edges of the outline with enough free space above them. Short risers (stair
/// steps up to `maxStep`) between walkable pieces are bridged, so a staircase is one line.
/// @param rings Collision rings, solid to the right.
/// @param solid Exact test of a point against the collision.
/// @param headroom Free space required above an edge (the height of a character).
/// @param maxStep Highest riser that is bridged.
/// @return Polylines `[x0, y0, x1, y1, ...]` from left to right, rounded to two decimals.
std::vector<Polyline> walkLines(const Rings& rings, const std::function<bool(double, double)>& solid,
                                double headroom, double maxStep);
} // namespace prkos::terrain
