/// @file
/// @brief Which of a long list of triangles can be seen in a part of the level, without changing their order.
/// @details The triangles of a level's buildings are drawn back to front, in one list, without a depth test
/// among themselves: their order is the picture. The list is made building by building and edge by edge, so
/// triangles next to each other in it mostly lie near each other. So it is cut into chunks of consecutive
/// triangles with a box round each, and only the chunks whose boxes reach into the part drawn are handed to
/// the GPU, in their order. What is left out would not have touched a pixel.
/// @code
///   const TriangleRuns runs(vertices);      // once, with the upload
///   runs.within(view, found);               // every frame
///   for (const auto& run : found) {
///       SDL_DrawGPUPrimitives(pass, run.count, 1, run.first, 0);
///   }
/// @endcode
#pragma once
#include "prkos/render/painterlyRenderer.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace prkos::paint {
/// @brief The chunks of a list of triangles and where they lie.
class TriangleRuns {
public:
    /// Triangles to a chunk. On examples/set-in-rock-2 (508775 triangles) a view 8 m wide gets 3.0 % of them
    /// in 9 draws on average; with 128 it is 1.9 % in 15, with 2048 6.1 % in 6.
    static constexpr std::size_t trianglesEach = 512;
    /// Vertices that follow each other in the list.
    struct Run {
        std::uint32_t first{}, count{};
        bool operator==(const Run&) const = default;
    };
    TriangleRuns() = default;
    explicit TriangleRuns(std::span<const BuildingVertex> vertices);
    /// @brief Find every triangle that can touch `area`, and some more.
    /// @param area Level metres as drawn. Give it a pixel to spare for the rounding of the projection.
    /// @param found Replaced by the runs, in the order of the list, joined where they follow each other.
    void within(const Bounds& area, std::vector<Run>& found) const;
    /// @return The box round all of them; all zero without any.
    const Bounds& bounds() const {
        return all;
    }

private:
    std::vector<Bounds> chunks;
    Bounds all{};
    std::uint32_t count{}; ///< Vertices.
};
} // namespace prkos::paint
