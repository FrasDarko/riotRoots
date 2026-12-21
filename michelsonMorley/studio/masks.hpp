/// @file
/// @brief The scene's obstacles as the three coverage masks Aether takes: light, collision and front.
/// @details Aether keeps three masks apart on purpose (`prkos/aether/frame.hpp`): what blocks light in the
/// plane, what particles and the medium collide with, and what stands in front of the medium for the camera.
/// `buildMasks` rasterises the exact solid parts of the obstacles (`obstacles.hpp`) into all three on one
/// grid over the extended area, by supersampling each cell `supersample` x `supersample` times:
///
/// - `light` = 1 - prod_i (1 - c_i (1 - tau_i)) over the obstacles that are R-HRC occluders: c_i is the share
///   of the cell obstacle i covers, tau_i its transmission (work order 05.3: the blocked share of a covered
///   part is c (1 - tau); Aether applies the medium's own attenuation, nothing is counted twice). Overlapping
///   occluders in one cell combine as independent covers, by that formula.
/// - `collision` = the share of the cell's samples inside any colliding obstacle (particles and flow: Aether
///   has one mask for both).
/// - `front` = the same for front-mask obstacles.
///
/// They reach Aether as masks only (`aether::Obstacles` without shapes), so no obstacle counts twice.
///
/// The grid: square cells of `maskCellFor(plan)` metres, half the transfer's cell, on the plane's lattice
/// (`snapToLattice`), so masks hold still as the camera moves. A mask larger than `maxMaskCells` takes
/// coarser cells (doubling until it fits): 3 masks x 2^21 cells x 4 bytes = 24 MiB at most. Aether takes
/// whole masks, so an edit rebuilds the whole mask; the dirty rectangle (old and new bounds of what changed)
/// is still worked out and reported, for the viewport and for a later partial update.
///
/// @code
///   using namespace michelsonMorley;
///   std::vector<MaskSource> sources = {{.parts = solidParts(wall.shape, wallPose), .light = true,
///                                       .transmission = 0, .collision = true}};
///   aether::GridMap map = maskGrid(plan.extended, maskCellFor(plan));
///   ObstacleMasks masks = buildMasks(sources, map);
///   aether::Obstacles obstacles = masks.obstacles(frameNumber);   // borrows the masks' cells
/// @endcode
#pragma once
#include "studio/obstacles.hpp"

#include "prkos/aether/frame.hpp"
#include "prkos/aether/plane.hpp"
#include "prkos/aether/quality.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace michelsonMorley {
/// Largest number of cells of one mask (see the file comment).
inline constexpr std::size_t maxMaskCells = std::size_t(1) << 21;

/// @brief One obstacle as the masks see it.
struct MaskSource {
    std::vector<SolidPart> parts{}; ///< World space.
    bool light = false;             ///< R-HRC occluder.
    double transmission = 0;        ///< 0..1, for the light mask.
    bool collision = false;
    bool front = false;
};

/// @brief The three masks on one grid.
struct ObstacleMasks {
    prkos::aether::GridMap map{};
    prkos::aether::Grid<float> light{}, collision{}, front{}; ///< Empty grids when no obstacle has that role.
    prkos::aether::PlaneRect
        dirty{};           ///< Old and new bounds of what changed since the last build; empty: none.
    std::uint64_t key = 0; ///< Identity of the inputs (`maskKey`).

    /// @return Aether's obstacles: these masks, no shapes. Borrows the cells: keep this object alive and
    /// unchanged while Aether uses the result.
    prkos::aether::Obstacles obstacles(std::uint64_t validFrame) const;
    /// @return The masks' coverage at a plane point (bilinear, as Aether samples them).
    float lightAt(prkos::WorldPoint p) const;
    float collisionAt(prkos::WorldPoint p) const;
    float frontAt(prkos::WorldPoint p) const;
};

/// @return Half the plan's transfer cell, or half its density cell when the transfer is off (the masks then
/// still serve collisions and the front of the fog).
double maskCellFor(const prkos::aether::TargetPlan& plan);
/// @return A grid of square `cellM` cells on the plane's lattice covering `area`; coarser when it would
/// exceed `maxCells`.
prkos::aether::GridMap maskGrid(const prkos::aether::PlaneRect& area, double cellM,
                                std::size_t maxCells = maxMaskCells);
/// @return A hash of everything the masks depend on: parts, roles and the grid.
std::uint64_t maskKey(std::span<const MaskSource> sources, const prkos::aether::GridMap& map);
/// @brief Rasterise. @param supersample Samples per cell side, 1 to 8. @param roles Which masks to make
/// (light, collision, front); the run makes only the collision mask for steps that draw nothing.
struct MaskRoles {
    bool light = true, collision = true, front = true;
};
ObstacleMasks buildMasks(std::span<const MaskSource> sources, const prkos::aether::GridMap& map,
                         int supersample = 4, MaskRoles roles = {});

/// @brief Keeps the last masks and rebuilds them only when their inputs changed.
/// @details Holds one set of masks (at most 24 MiB, see the file comment); invalidated by any change of
/// parts, roles, transmission or grid. Not thread-safe: one owner (the preview worker).
class MaskCache {
public:
    /// @return The masks for these inputs, built now or kept from the last call with the same key.
    const ObstacleMasks& get(std::span<const MaskSource> sources, const prkos::aether::GridMap& map,
                             MaskRoles roles = {});
    /// @return Whether the last `get` had to rebuild.
    bool rebuilt() const {
        return lastRebuilt;
    }
    void clear();

private:
    ObstacleMasks masks{};
    std::vector<std::uint64_t> sourceKeys{};
    std::vector<prkos::aether::PlaneRect> sourceBounds{};
    std::uint64_t rolesKey = ~std::uint64_t{0};
    bool lastRebuilt = false;
    bool valid = false;
};
} // namespace michelsonMorley
