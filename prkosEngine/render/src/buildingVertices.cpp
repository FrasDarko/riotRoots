#include "prkos/render/buildingVertices.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::paint {
namespace {
std::int8_t signedByte(float c) {
    return std::int8_t(std::lround(std::clamp(c, -1.f, 1.f) * 127));
}
std::uint8_t byte(float c) {
    return std::uint8_t(std::lround(std::clamp(c, 0.f, 1.f) * 255));
}
BuildingVertex vertex(float x, float y, float depth, const std::array<float, 3>& normal, float open,
                      bool thin) {
    const auto light = std::max(signedByte(open), std::int8_t(1));
    return {x,
            y,
            depth,
            {signedByte(normal[0]), signedByte(normal[1]), signedByte(normal[2]),
             thin ? std::int8_t(-light) : light}};
}
/// A lamp's metal or glass (fixture.glsl).
BuildingVertex fitting(const buildings::MeshVertex& v) {
    auto out = vertex(v.x, v.y, v.depth, v.normal, 1, false);
    out.normal[3] = 0;
    out.settled = {byte(buildings::openness(v)),
                   std::uint8_t((v.fitting >> 8 & 127) * 2 + (v.stuff == buildings::Stuff::Glass)), 255,
                   std::uint8_t(v.fitting & 255)};
    return out;
}
std::vector<BuildingVertex> plain(std::span<const buildings::MeshVertex> vertices) {
    std::vector<BuildingVertex> out;
    out.reserve(vertices.size());
    for (const auto& v : vertices) {
        if (v.stuff != buildings::Stuff::Cast) {
            out.push_back(fitting(v));
            continue;
        }
        out.push_back(vertex(v.x, v.y, v.depth, v.normal, buildings::openness(v), v.thin));
        out.back().settled = {0, 0, byte(v.clean), byte(v.groove)};
    }
    return out;
}
} // namespace

std::vector<BuildingVertex> buildingVertices(const buildings::Mesh& mesh) {
    return plain(mesh.vertices);
}

std::shared_ptr<const std::vector<BuildingVertex>> glassVertices(const buildings::Mesh& mesh) {
    return mesh.glass.empty() ? nullptr
                              : std::make_shared<const std::vector<BuildingVertex>>(plain(mesh.glass));
}

std::vector<BuildingVertex> buildingVertices(const buildings::Mesh& mesh,
                                             std::span<const terrainContact::ShellVertex> shell) {
    std::vector<BuildingVertex> out;
    out.reserve(shell.size());
    for (const auto& v : shell) {
        if (mesh.vertices[v.triangle].stuff != buildings::Stuff::Cast) { // kept as it was, corner by corner
            const auto corner = std::ranges::max_element(v.weights) - v.weights.begin();
            out.push_back(fitting(mesh.vertices[v.triangle + size_t(corner)]));
            continue;
        }
        std::array<float, 3> normal{};
        float open = 0, clean = 0, groove = 0;
        for (size_t k = 0; k < 3; ++k) { // of the triangle, as they would be interpolated over it
            const auto& corner = mesh.vertices[v.triangle + k];
            for (size_t axis = 0; axis < 3; ++axis) {
                normal[axis] += v.weights[k] * corner.normal[axis];
            }
            open += v.weights[k] * buildings::openness(corner);
            clean += v.weights[k] * corner.clean;
            groove += v.weights[k] * corner.groove;
        }
        out.push_back(vertex(v.x, v.y, v.depth, normal, open, mesh.vertices[v.triangle].thin));
        out.back().settled = {byte(v.minerals), byte(v.sediment), byte(clean), byte(groove)};
    }
    return out;
}

void showFittings(std::vector<BuildingVertex>& vertices, FittingView view) {
    const auto ofGlass = [](const BuildingVertex& v) { return v.normal[3] == 0 && (v.settled[1] & 1); };
    if (view == FittingView::WithoutGlass) {
        std::erase_if(vertices, ofGlass); // all three corners of a triangle or none
    } else if (view == FittingView::OneStuff) {
        for (auto& v : vertices) {
            v.settled[1] = std::uint8_t(v.settled[1] - ofGlass(v));
        }
    }
}
} // namespace prkos::paint
