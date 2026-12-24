/// @file
/// @brief One orthographic, opaque painter pass in physical pixels, Z in [0,1] with zero nearest.
/// @code
///   OcclusionMask mask;
///   mask.clear(1280,720,160);
///   mask.cover(triangle, .25, 8);
///   bool hidden=mask.provenHidden({200,220,200,260}, .5, 1);
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <array>
#include <cstdint>
namespace prkos::sokrat {
/// A cell must be inside one inset triangle. Both the depth and the draw order must prove replacement.
/// An unhandled clip, moving surface or different pass must never be supplied to cover().
class OcclusionMask {
public:
    using Triangle = std::array<WorldPoint, 3>;
    /// Start a new view. Invalid or over-capacity dimensions leave the entire view visible.
    bool clear(int pixelWidth, int pixelHeight, int columns = 160);
    /// Retain the same mask on an exact cache hit, but renew the CPU work allowance.
    void renew() {
        tests = 0;
    }
    /// Supply the farthest depth of the triangle including numerical error. Order increases with draw time.
    void cover(const Triangle& triangle, double farDepth, std::uint32_t order);
    /// Test a conservative box, padded by another cell here. Invalid, off-screen or uncertain means visible.
    bool provenHidden(Bounds pixels, double closest, std::uint32_t order);
    /// Count all visited cells, even when the proof stops at a hole.
    unsigned visits() const {
        return tests;
    }
    static constexpr unsigned limit = 100000;

private:
    struct Cell {
        std::uint32_t order;
        std::uint16_t depth;
    };
    std::array<Cell, 160 * 96> grid;
    int width{}, height{}, cols{}, rows{};
    unsigned tests{};
};
} // namespace prkos::sokrat
