/// @file
/// @brief Light carried through the plane: Reciprocal Holographic Radiance Cascades (R-HRC), on the CPU.
/// @details One transfer for everything: every source and every emitting particle adds to one emission
/// image `S`, every wall and every bit of smoke to one transmittance image `T`, and one pass over the whole
/// active area gives the light each cell receives. The cost does not grow with the number of sources.
///
/// Per cell: `S` is the light it sends out (linear RGB, already shaped by its emission mask), and
/// `T = clamp((1 - C) * exp(-sigmaT * rho * ds), 0, 1)` what it lets through, from the coverage `C` of opaque
/// obstacles, the density `rho` of the medium, its extinction `sigmaT` per metre and the step `ds` (one cell
/// along the main axis). An empty cell has S = 0 and T = 1.
///
/// The transfer runs in two orientations: main axis x, then main axis y with the coordinates swapped. In
/// each, the main axis is padded to `N`, a power of two (padding is black and opaque), and the cross axis
/// gets one extra row that absorbs everything, so that no light wraps round from one edge to the other.
/// Records of a level of length `m` are indexed by block, cross offset `d` in [-m, m] and start row; each
/// holds the light leaving it leftwards `L` and rightwards `R`, and its transmittance `T`.
///
/// - Leaves (m = 1): `L = R = S`, `T = T` of the cell, for d = -1, 0, 1.
/// - Up: a parent of length 2m and offset d joins a left child (offset a, row y) and a right child (offset
///   b, row y + a): `L = L_A + T_A L_B`, `R = R_B + T_B R_A`, `T = T_A T_B`, summed over the branches of
///   `branches(d, m)` with their weights.
/// - Top (m = N): nothing comes in from outside; each line gets the measure
///   `M = e / (2 pi N (1 + s^2)^(3/2))`, `s = d / N`, with e = 1/2 on the diagonals both orientations share.
/// - Down: each branch of weight w passes `q = w M` to both children and the light arriving from each side:
///   `I_L,A += w I_L`, `I_R,A += w T_B I_R + q L_B`, `I_L,B += w T_A I_L + q R_A`, `I_R,B += w I_R`.
/// - The light a cell receives is the sum of `I_L + I_R` over its leaves and both orientations, divided by
///   the cell size so that it does not depend on the resolution: a source of intensity P gives P / (2 pi r)
///   at r metres in open space.
///
/// `Order::Gather` runs the down pass as the GPU does (`shaders/rhrcDown.comp`): one worker per child
/// record, which finds its parents itself, so no two workers ever add to the same record. `Order::Scatter`
/// follows the formulas above literally. Both give the same numbers; a test holds them together.
///
/// This is an independent implementation from the published description of Reciprocal HRC (Orion Reed) and
/// of HRC (Freeman, Sannikov, Margel, arXiv 2505.02041); it is not claimed to match the author's program
/// pixel for pixel. Only direct light is carried: one bounce into the camera is the composition's work.
///
/// @code
///   using namespace prkos::aether;
///   TransferImage scene({64, 36});                 // S = 0, T = 1
///   scene.emission.at(10, 18) = {4, 3, 2};
///   for (int y = 0; y < 36; y++) { scene.transmittance.at(32, y) = 0; }   // a wall from edge to edge
///   Grid<Rgb> light = transferLight(scene, .25);   // cells of 25 cm; nothing passes the wall
/// @endcode
#pragma once
#include "prkos/aether/types.hpp"

#include <array>
#include <cstdint>

namespace prkos::aether {
/// @brief What the transfer reads: emission and transmittance per cell.
struct TransferImage {
    Grid<Rgb> emission;
    Grid<float> transmittance;

    TransferImage() = default;
    explicit TransferImage(GridSize size) : emission(size), transmittance(size, 1.f) {}
    GridSize size() const {
        return emission.size;
    }
};

/// @return The transmittance of one cell: `clamp((1 - coverage) * exp(-sigmaT * density * stepM), 0, 1)`.
/// A negative or non-finite density counts as none; full coverage blocks everything.
float cellTransmittance(float coverage, float density, float sigmaT, float stepM);

/// @brief One branch of the up pass: children offsets a (left) and b (right) and the weight.
struct Branch {
    int a = 0, b = 0;
    float w = 0;
};
/// @brief The branches of a parent of length 2m and offset d, |d| <= 2m. Weights add up to one.
/// Odd d: (k, k+1) and (k+1, k), 1/2 each, k = floor(d / 2). Even d inside: (k, k) 3/4, (k-1, k+1) and
/// (k+1, k-1) 1/8 each, k = d / 2. Ends d = +-2m: (d/2, d/2) alone. Division rounds towards minus infinity.
struct Branches {
    std::array<Branch, 3> list{};
    int count = 0;
};
Branches branches(int d, int m);

/// @return Floor division for any signs: the rounding the branches need (`-3 / 2` is -2, not -1).
constexpr int floorDiv(int a, int b) {
    const int q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}
/// @return The positive remainder of a by b, b > 0.
constexpr int positiveMod(int a, int b) {
    const int r = a % b;
    return r < 0 ? r + b : r;
}

/// @brief How the down pass is ordered (see the file comment).
enum class Order { Gather, Scatter };

/// @brief The light each cell receives, linear RGB, per metre of cell (independent of resolution).
/// @param cellM Size of a cell, metres (cells are square).
/// @note CPU reference: memory and time grow as N log N per row. For tests, tools and
/// small previews, not for frames of a game.
Grid<Rgb> transferLight(const TransferImage& image, double cellM, Order order = Order::Gather);

/// @brief The same for one orientation only (main axis x), cells unscaled: for tests of reciprocity and
/// of the measure.
Grid<Rgb> transferOneOrientation(const TransferImage& image, Order order);

/// @brief The sum of the measure over a cell's leaves, both orientations: the same in every cell away from
/// the edges (0.450 in the reference normalisation). For tests.
Grid<float> transferMeasure(GridSize size);

/// Only blocks touching the grid need incoming light. Up also stores one black sibling when the
/// last block is unpaired. This preserves padded R-HRC at the boundary without solving empty blocks.
struct TransferLevel {
    int blocks;
    std::uint64_t upRecords, downRecords;
};
constexpr TransferLevel transferLevel(int main, int rows, int length) {
    const int blocks = (main + length - 1) / length;
    const auto stride = std::uint64_t(2 * length + 1) * std::uint64_t(rows);
    return {blocks, std::uint64_t(blocks + blocks % 2) * stride, std::uint64_t(blocks) * stride};
}

/// @brief Storage for one orientation of the GPU transfer.
struct TransferMemory {
    int mainLength = 0;          ///< N: the main axis, padded to a power of two.
    int crossLength = 0;         ///< Cross axis plus the absorbing row.
    std::uint64_t upRecords = 0; ///< Levels 1 to N/2, all kept until the down pass reads them.
    std::uint64_t leafRecords = 0, largestLevel = 0, largestDown = 0;
    int levels = 0;
    std::uint64_t upBytes = 0;                    ///< At `bytesPerRecord`.
    std::uint64_t downABytes = 0, downBBytes = 0; ///< Largest even and odd levels of incoming light.
    std::uint64_t downBytes = 0;                  ///< Both buffers at `bytesPerDown`.
};
/// One uvec4 in rhrc.glsl holds two RGB triples in half floats and a full precision scalar.
inline constexpr int transferRecordBytes = 16;
/// @param main Cells along the main axis. @param cross Cells across it.
TransferMemory transferMemory(int main, int cross, int bytesPerRecord = transferRecordBytes,
                              int bytesPerDown = transferRecordBytes);
/// Both orientations reuse these buffers. The largest up and down allocations can be on different axes.
struct TransferBuffers {
    TransferMemory x, y;
    std::uint64_t up, downA, downB;
};
TransferBuffers transferBuffers(GridSize size, int bytesPerRecord = transferRecordBytes,
                                int bytesPerDown = transferRecordBytes);
std::uint64_t transferBytes(GridSize size, int bytesPerRecord = transferRecordBytes,
                            int bytesPerDown = transferRecordBytes);

/// @return The smallest power of two not below n (n >= 1).
constexpr int nextPowerOfTwo(int n) {
    int p = 1;
    while (p < n) {
        p *= 2;
    }
    return p;
}
} // namespace prkos::aether
