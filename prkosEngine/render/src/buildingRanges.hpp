/// @file
/// @brief Optional camera spans over the immutable building upload. Shadows and skin still use TriangleRuns.
/// @code BuildingRanges spans; spans.prepare(vertices, 2); @endcode
#pragma once
#include "triangleRuns.hpp"
namespace prkos::paint {
/// Each range stays inside a frustum chunk. The proxy points to one real opaque triangle.
/// A range's vertex offset is its stable order key until this upload is replaced.
struct BuildingRange {
    float left, right, top, bottom, closest;
    std::uint32_t first, count, proxy;
};
/// Fixed capacity per building list. On overflow the unindexed suffix stays in its original runs.
struct BuildingRanges {
    static constexpr std::size_t capacity = 32768;
    std::array<BuildingRange, capacity> spans;
    std::size_t used{};
    /// Split long walks at triangle boundaries, keeping small details batched with their base.
    void prepare(std::span<const BuildingVertex> vertices, double metres);
};
} // namespace prkos::paint
