#include "paintLayout.hpp"
#include <algorithm>
namespace prkos::paint {
namespace {
bool intersects(const organic::Bounds& a, const organic::Bounds& b) {
    return a.left <= b.right && a.right >= b.left && a.top <= b.bottom && a.bottom >= b.top;
}
} // namespace
organic::Bounds vertexBounds(std::span<const Vertex> vertices) {
    organic::Bounds bounds{1e30, -1e30, 1e30, -1e30};
    for (const auto& v : vertices) {
        bounds.left = std::min(bounds.left, double(v.x));
        bounds.right = std::max(bounds.right, double(v.x));
        bounds.top = std::min(bounds.top, double(v.y));
        bounds.bottom = std::max(bounds.bottom, double(v.y));
    }
    return bounds;
}
// Paint operations may cross each other only if their complete triangle bounds are disjoint.
// Consecutive same-material draws in the resulting topological order become one contiguous range.
void batchDisjoint(Mesh& mesh) {
    std::vector<organic::Bounds> bounds;
    for (const auto& batch : mesh.batches) {
        bounds.push_back(vertexBounds(std::span(mesh.vertices).subspan(batch.first, batch.count)));
    }
    std::vector<Vertex> vertices(mesh.vertices.begin(), mesh.vertices.begin() + mesh.maskCount);
    vertices.reserve(mesh.vertices.size());
    std::vector<Batch> batches;
    // Bound the search on large user-authored constructions. Relative order across blocks stays fixed.
    constexpr size_t schedulingBlock = 160;
    std::vector<size_t> pending;
    pending.reserve(schedulingBlock);
    for (size_t base = 0; base < bounds.size(); base += schedulingBlock) {
        for (size_t i = base; i < std::min(base + schedulingBlock, bounds.size()); ++i) {
            pending.push_back(i);
        }
        while (!pending.empty()) {
            auto next = pending.begin();
            if (!batches.empty()) {
                for (auto it = pending.begin(); it != pending.end(); ++it) {
                    if (mesh.batches[*it].sameFinish(batches.back()) &&
                        std::none_of(pending.begin(), it,
                                     [&](size_t prior) { return intersects(bounds[prior], bounds[*it]); })) {
                        next = it;
                        break;
                    }
                }
            }
            const auto source = mesh.batches[*next];
            if (batches.empty() || !batches.back().sameFinish(source)) {
                batches.push_back({source.material, static_cast<std::uint32_t>(vertices.size()), 0,
                                   source.element, source.role});
            }
            batches.back().count += source.count;
            const auto first = mesh.vertices.begin() + source.first;
            vertices.insert(vertices.end(), first, first + source.count);
            pending.erase(next);
        }
    }
    mesh.vertices = std::move(vertices);
    mesh.batches = std::move(batches);
}

void PaintPartition::build(const Mesh& mesh) {
    chunks.clear();
    // Case A fits comfortably in a single submission. Larger D/E meshes amortize the scan when cropped.
    if (mesh.vertices.size() < 16000) {
        return;
    }
    auto split = [&](Batch batch) {
        for (auto first = batch.first; first < batch.first + batch.count;) {
            const auto count = std::min(96u, batch.first + batch.count - first);
            // Include all three vertices of each fan triangle, including its distant parity anchor.
            chunks.push_back({vertexBounds(std::span(mesh.vertices).subspan(first, count)),
                              {batch.material, first, count, batch.element, batch.role}});
            first += count;
        }
    };
    split({Material::Count, 0, mesh.maskCount});
    for (auto batch : mesh.batches) {
        split(batch);
    }
}
void PaintPartition::select(const organic::Bounds& clip, std::vector<Batch>& output) const {
    output.clear();
    for (const auto& chunk : chunks) {
        if (!intersects(chunk.bounds, clip)) {
            continue;
        }
        const auto batch = chunk.batch;
        if (!output.empty() && output.back().sameFinish(batch) &&
            output.back().first + output.back().count == batch.first) {
            output.back().count += batch.count;
        } else {
            output.push_back(batch);
        }
    }
}
} // namespace prkos::paint
