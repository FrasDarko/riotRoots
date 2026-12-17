/// @file
/// @brief Layer 2 of the terrain generator: from the layout's region classification to vector outlines.
/// @details Port of `src/trace.js` of the reference (`Rock.trace`). Pure; depends on core.hpp and
/// layout.hpp.
///
/// The region field is sampled sparsely so that it scales to large worlds: a coarse pass (every
/// `coarse` units) finds the cells whose corners differ or that touch small features (blocks,
/// openings, arches); only those cells are refined to `grid` units. Marching squares then traces
/// outlines, and every outline vertex is moved onto the true edge by bisection, so the result does
/// not show the grid. Rings are closed polygons `[x0, y0, x1, y1, ...]` oriented so that the solid
/// lies to the RIGHT of the walking direction (y down).
///
/// @code
///   using namespace prkos::terrain;
///   const trace::Field F = trace::sampleField(L, {.grid = 2, .coarse = 6, .capBand = layout::CAP_BAND});
///
///   // Outline of the front rock: a 0/1 mask per node, and the exact test the vertices are refined with.
///   auto isFront = [&](std::size_t k) {
///       return (F.val[k] & trace::CODE_MASK) == int(layout::Region::Front) ? 1 : 0;
///   };
///   auto inFront = [&](double x, double y) { return layout::regionAt(L, x, y) == layout::Region::Front; };
///   const Rings front = trace::contours(F, isFront, inFront, 5, 0.35);
/// @endcode
#pragma once
#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/layout.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace prkos::terrain::trace {
/// @name Bits of a node value (`Rock.trace.FLAG`)
/// @{
inline constexpr int CODE_MASK = 7; ///< The low bits hold the region code (layout::Region, 0..4).
inline constexpr int CAP = 8;       ///< Front rock within `capBand` below the top of its surface.
inline constexpr int BELOW = 16;    ///< Below the ground line.
inline constexpr int OUT = 32;      ///< Outside the world. Such a node carries no other bit.
/// @}

/// @brief A regular grid of nodes of which only some coarse cells can contain outline edges.
/// @details Node (i, j) lies at (X(i), Y(j)). The nodes form `nCx * nCy` coarse cells of `q * q` grid
/// cells each, so `nx == nCx * q + 1` and `ny == nCy * q + 1`. It is the part of a Field that
/// contours needs; gridContours builds one with q = 1 for a dense local mask.
struct Grid {
    int nx{}, ny{};    ///< Number of nodes per row / per column.
    int q{1};          ///< Grid cells per coarse cell edge.
    int nCx{}, nCy{};  ///< Number of coarse cells per row / per column.
    double x0{}, y0{}; ///< World position of node (0, 0).
    double g{};        ///< Node spacing, world units.
    /// Per coarse cell (row by row, `nCx * nCy`): 1 = refined, may contain outline edges.
    std::vector<std::uint8_t> act;

    double X(int i) const {
        return x0 + i * g;
    }
    double Y(int j) const {
        return y0 + j * g;
    }
};

/// @brief The sparse region field of a layout: a Grid whose nodes carry a region code and flag bits.
struct Field : Grid {
    /// Node values, row by row (`nx * ny`): `layout::Region | CAP | BELOW`, or `OUT`.
    std::vector<std::uint8_t> val;
    double capBand{}; ///< The cap band the CAP bit was computed with.
};

/// @brief Sampling options of sampleField. A zero means "use the default", as in the reference.
struct FieldOptions {
    double grid = 2;    ///< Node spacing in world units.
    double coarse = 6;  ///< Size of a coarse cell in world units (rounded to a multiple of `grid`).
    double capBand = 0; ///< Front rock less than this far below the top of its surface gets the CAP bit.
};

/// @brief Sample the region classification of a layout on a sparse grid.
/// @details The field covers the world's width and the band from just above the highest rock down
/// to the bottom of the world. Cost is proportional to the length of the outlines, not to the area.
Field sampleField(const layout::Layout& L, const FieldOptions& opts = {});

/// @brief 0 / 1 mask of the node with index k (`j * nx + i`).
using NodeMask = std::function<int(std::size_t)>;
/// @brief Exact test of a world point against the shape being traced; must agree with the mask at
/// the nodes. Used to move outline vertices onto the true edge and to orient the rings.
using Inside = std::function<bool(double, double)>;

/// @brief Trace the outlines of a node mask with marching squares.
/// @param F The grid. Only cells inside active coarse cells, and the border of the grid, are visited.
/// @param m Mask of a node: 0 or 1. Nodes outside the grid count as 0.
/// @param inside Exact test for the bisection.
/// @param steps Number of bisection steps per vertex (each halves the error; 5 gives grid / 64).
/// @param eps Tolerance of the simplification of the rings, world units.
/// @return Closed rings, solid to the right; rings with fewer than three points or an area below
/// 1.5 square units are dropped. The order follows the order in which the cells were visited.
Rings contours(const Grid& F, const NodeMask& m, const Inside& inside, int steps, double eps);

/// @brief Dense tracing of a local region.
/// @details The mask is given per node of a regular grid starting at (x0, y0) with spacing `grid`;
/// the edges are refined by bisection with `inside`. Same ring rules as contours. Used for features
/// that do not follow the layout's region field (rock beds, the gaps between ribs).
/// @param mask `nx * ny` values, row by row, each 0 or 1.
Rings gridContours(double x0, double y0, int nx, int ny, double grid, std::span<const std::uint8_t> mask,
                   const Inside& inside, int steps, double eps);
} // namespace prkos::terrain::trace
