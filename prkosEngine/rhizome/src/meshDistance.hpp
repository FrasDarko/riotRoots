/// @file
/// @brief Internal: how far every corner of a mesh is over its surface from where a wave starts.
/// @details Dijkstra's search over the corners, but a corner is reached over the triangles as the wave runs
/// through them, not along their sides only: the ways it finds are as straight as the surface allows.
///
/// @code
///   MeshDistance wave;                       // kept: it allocates only for a larger mesh than any before
///   wave.begin(shape, mesh);
///   wave.reach(corner, 0);                   // from here; more than one is fine
///   while (!wave.run(40)) {}                 // forty corners at a time, or run() for all
///   wave.value[corner - mesh.vertex];
/// @endcode
#pragma once
#include "prkos/rhizome/surface.hpp"
#include <cstdint>
#include <utility>
#include <vector>

namespace prkos::rhizome::detail {
class MeshDistance {
public:
    void reserve(std::size_t corners, std::size_t triangles);
    void begin(const Shape& shape, const Mesh& mesh);
    /// @param corner Into Shape::vertices.
    void reach(std::uint32_t corner, double value);
    /// @param corners After so many it leaves the rest for the next call. @return Whether all are reached.
    bool run(std::size_t corners = std::size_t(-1));
    std::vector<float> value; ///< By corner, from Mesh::vertex on; infinite where the wave did not come.

private:
    Vec3 at(std::uint32_t corner) const {
        return shape_->vertices[corner].wide();
    }
    const Shape* shape_{};
    Mesh mesh_{};
    std::vector<std::uint32_t> star_, firstStar_; ///< The triangles round each corner.
    std::vector<std::pair<float, std::uint32_t>> open_;
};
} // namespace prkos::rhizome::detail
