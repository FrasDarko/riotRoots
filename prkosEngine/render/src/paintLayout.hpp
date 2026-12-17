/// @file
/// @brief Disposable draw ordering and visibility for immutable island-local triangle lists.
#pragma once
#include "prkos/render/painterlyMesh.hpp"
namespace prkos::paint {
/// @brief Conservative local-metre AABB of a nonempty span of triangle-list vertices.
organic::Bounds vertexBounds(std::span<const Vertex> vertices);
/// @brief Repack paint vertices so disjoint operations of the same material can share a draw.
/// @post The parity prefix and the base steel quad keep their original positions. Touching or
/// overlapping operations retain painter order. Call once before uploading a replacement mesh.
void batchDisjoint(Mesh& mesh);
/// @brief Owned conservative index. Bounds use island-local metres, positive Y down.
class PaintPartition {
public:
    /// @brief Index sufficiently large meshes once, after ordering and before discarding CPU vertices.
    void build(const Mesh& mesh);
    /// @return Reserved CPU storage in bytes, excluding the object's inline fields.
    size_t bytes() const {
        return chunks.capacity() * sizeof(Chunk);
    }
    /// @return Number of cached triangle groups. Zero selects the whole-island fast path.
    size_t size() const {
        return chunks.size();
    }
    /// @brief Write only visible contiguous ranges in original order to caller-owned reusable storage.
    /// @param clip Island-local viewport expanded by one drawable pixel for projection roundoff.
    /// @param output Replaced on every call. Material::Count marks parity ranges before surface ranges.
    void select(const organic::Bounds& clip, std::vector<Batch>& output) const;

private:
    struct Chunk {
        organic::Bounds bounds;
        Batch batch;
    };
    std::vector<Chunk> chunks;
};
} // namespace prkos::paint
