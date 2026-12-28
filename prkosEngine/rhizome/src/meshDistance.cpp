#include "meshDistance.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace prkos::rhizome::detail {
namespace {
constexpr float far = std::numeric_limits<float>::infinity();
/// How far a corner lies when a wave comes over the triangle from its other two.
double overTriangle(double a, double b, double ab, double ac, double bc) {
    // The three rolled out: A at the origin, B along x, C above; the wave's source below, where the two
    // distances say.
    const double cx = (ab * ab + ac * ac - bc * bc) / (2 * ab),
                 cy = std::sqrt(std::max(0., ac * ac - cx * cx));
    const double sx = (ab * ab + a * a - b * b) / (2 * ab), s2 = a * a - sx * sx;
    if (s2 >= 0 && cy > 0) {
        const double sy = -std::sqrt(s2);
        const double cross = sx + (cx - sx) * (-sy) / (cy - sy); // where the ray passes between A and B
        if (cross >= 0 && cross <= ab) {
            return std::hypot(cx - sx, cy - sy);
        }
    }
    return std::min(a + ac, b + bc);
}
} // namespace

void MeshDistance::reserve(std::size_t corners, std::size_t triangles) {
    value.reserve(corners);
    firstStar_.reserve(corners + 2);
    star_.reserve(3 * triangles);
    open_.reserve(6 * triangles + corners);
}
void MeshDistance::begin(const Shape& shape, const Mesh& mesh) {
    shape_ = &shape;
    mesh_ = mesh;
    value.assign(mesh.vertices, far);
    open_.clear();
    firstStar_.assign(mesh.vertices + 2, 0);
    for (std::uint32_t t = 0; t < mesh.triangles; ++t) {
        for (const auto c : shape.triangles[mesh.triangle + t].corner) {
            ++firstStar_[c - mesh.vertex + 2];
        }
    }
    for (std::size_t v = 2; v < firstStar_.size(); ++v) {
        firstStar_[v] += firstStar_[v - 1];
    }
    star_.resize(3 * std::size_t(mesh.triangles));
    for (std::uint32_t t = 0; t < mesh.triangles; ++t) {
        for (const auto c : shape.triangles[mesh.triangle + t].corner) {
            star_[firstStar_[c - mesh.vertex + 1]++] = t;
        }
    }
}
void MeshDistance::reach(std::uint32_t corner, double distance) {
    auto& known = value[corner - mesh_.vertex];
    if (float(distance) < known) {
        known = float(distance);
        open_.emplace_back(known, corner);
        std::ranges::push_heap(open_, std::greater<>{});
    }
}
bool MeshDistance::run(std::size_t corners) {
    for (; !open_.empty() && corners > 0; --corners) {
        std::ranges::pop_heap(open_, std::greater<>{});
        const auto [from, corner] = open_.back();
        open_.pop_back();
        const auto v = corner - mesh_.vertex;
        if (from > value[v]) {
            continue;
        }
        for (auto s = firstStar_[v]; s < firstStar_[v + 1]; ++s) {
            const auto& c = shape_->triangles[mesh_.triangle + star_[s]].corner;
            for (std::size_t k = 0; k < 3; ++k) {
                if (c[k] == corner) {
                    continue;
                }
                const auto other = c[(k + 1) % 3] == corner ? c[(k + 2) % 3] : c[(k + 1) % 3];
                const double ac = math::length(at(c[k]) - at(corner));
                double reached = from + ac;
                if (const double b = value[other - mesh_.vertex]; b < far) {
                    reached = std::min(reached, overTriangle(from, b, math::length(at(other) - at(corner)),
                                                             ac, math::length(at(c[k]) - at(other))));
                }
                reach(c[k], reached);
            }
        }
    }
    return open_.empty();
}
} // namespace prkos::rhizome::detail
