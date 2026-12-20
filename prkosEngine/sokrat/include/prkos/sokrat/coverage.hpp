/// @file
/// @brief Which prepared pieces stand in for the pieces of a picture that are not ready yet.
/// @details A picture made of tiles must never show a hole where a tile is late: something prepared earlier,
/// or coarser, stands in. This header decides what stands in where, on a grid of whole cells, so that the
/// pieces neither overlap (a place is painted once) nor leave a gap through rounding. Tiles of different
/// resolutions share one grid when each is a power of two of its finest cells.
///
/// @code
///   using namespace prkos::sokrat;
///   const std::array<Source, 2> ready{{{.cells = {0, 0, 4, 8}, .id = 7},      // best first
///                                      {.cells = {0, 0, 64, 64}, .id = 9}}};  // the coarse one last
///   Cover cover;
///   coverFrom({0, 0, 8, 8}, ready, cover);       // the place of a tile that is late
///   for (const Piece& piece : cover.pieces) { /* draw piece.cells of the tile piece.id */ }
///   if (!cover.rest.empty()) { /* nothing covers these: a hole */ }
/// @endcode
#pragma once
#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace prkos::sokrat {
/// @brief A rectangle of whole cells, [x0, x1) x [y0, y1).
struct Cells {
    int x0{}, y0{}, x1{}, y1{};
    bool empty() const {
        return x1 <= x0 || y1 <= y0;
    }
    /// @return How many cells it holds.
    std::int64_t area() const {
        return empty() ? 0 : std::int64_t(x1 - x0) * (y1 - y0);
    }
    /// @return What both hold; empty when they do not meet.
    Cells meet(const Cells& other) const {
        return {std::max(x0, other.x0), std::max(y0, other.y0), std::min(x1, other.x1),
                std::min(y1, other.y1)};
    }
    /// @return The smallest rectangle that holds both.
    Cells around(const Cells& other) const {
        return {std::min(x0, other.x0), std::min(y0, other.y0), std::max(x1, other.x1),
                std::max(y1, other.y1)};
    }
    auto operator<=>(const Cells&) const = default;
};
/// @brief Something prepared that can be shown over `cells`.
struct Source {
    Cells cells;
    std::uint32_t id{}; ///< The caller's.
};
/// @brief A part of a source to be shown.
struct Piece {
    Cells cells;
    std::uint32_t id{};
    bool operator==(const Piece&) const = default;
};
/// @brief What covers a place: pieces apart from each other, and what nothing covers.
struct Cover {
    std::vector<Piece> pieces;
    std::vector<Cells> rest;

private:
    std::vector<Cells> scratch; ///< Kept between calls, so that a frame allocates nothing.
    friend void coverFrom(const Cells&, std::span<const Source>, Cover&);
};
/// @brief Cover `wanted` from `sources`, the first that reaches a cell taking it.
/// @param out Replaced. Its pieces and its rest together are `wanted`, each cell once.
void coverFrom(const Cells& wanted, std::span<const Source> sources, Cover& out);
} // namespace prkos::sokrat
