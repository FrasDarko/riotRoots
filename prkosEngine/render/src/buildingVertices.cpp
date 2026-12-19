#include "prkos/render/buildingVertices.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::paint {
namespace ochre = terrain::paint::ochre;
namespace {
// A surface at `x`, `y`, `depth` in the colour `rgb` it has under `light`, of which the share `direct` is the
// sun's.
BuildingVertex vertex(float x, float y, float depth, const std::array<float, 3>& rgb, float light,
                      float direct, const std::array<float, 3>& normal) {
    const auto byte = [](float c) { return std::uint8_t(std::lround(std::clamp(c, 0.f, 1.f) * 255)); };
    const auto sign = [](float c) { return std::int8_t(std::lround(std::clamp(c, -1.f, 1.f) * 127)); };
    return {x,
            y,
            depth,
            {byte(rgb[0]), byte(rgb[1]), byte(rgb[2]), byte(direct)},
            {sign(normal[0]), sign(normal[1]), sign(normal[2]), sign(light)}};
}
} // namespace

std::vector<BuildingVertex> buildingVertices(const buildings::Mesh& mesh, const std::array<float, 3>& sun) {
    std::vector<BuildingVertex> out;
    out.reserve(mesh.vertices.size());
    for (const auto& v : mesh.vertices) {
        out.push_back(vertex(v.x, v.y, v.depth, buildings::neutralColour(v, sun),
                             buildings::lightness(v, sun), buildings::directShare(v, sun), v.normal));
    }
    return out;
}

std::vector<BuildingVertex> buildingVertices(const buildings::Mesh& mesh, const std::array<float, 3>& sun,
                                             std::span<const terrainContact::ShellVertex> shell,
                                             const ochre::LinearPalette& palette) {
    std::vector<BuildingVertex> out;
    out.reserve(shell.size());
    for (const auto& v : shell) {
        std::array<float, 3> rgb{}, normal{};
        double light = 0, direct = 0;
        for (size_t k = 0; k < 3; ++k) { // the light of the triangle, as it would be interpolated over it
            if (v.weights[k] == 0) {
                continue;
            }
            const auto& corner = mesh.vertices[v.triangle + k];
            const auto c = buildings::neutralColour(corner, sun);
            for (size_t channel = 0; channel < 3; ++channel) {
                rgb[channel] += v.weights[k] * c[channel];
                normal[channel] += v.weights[k] * corner.normal[channel];
            }
            const double lit = double(v.weights[k]) * buildings::lightness(corner, sun);
            light += lit;
            direct += lit * buildings::directShare(corner, sun);
        }
        if ((v.minerals > 0 || v.sediment > 0) && light > 0) {
            terrain::paint::Colour albedo{};
            for (size_t channel = 0; channel < 3; ++channel) {
                albedo[channel] = ochre::toLinear(rgb[channel] / light);
            }
            albedo = ochre::settled(albedo, v.minerals, v.sediment, ochre::Ground::Shell, palette);
            for (size_t channel = 0; channel < 3; ++channel) {
                rgb[channel] = float(ochre::toSrgb(albedo[channel]) * light);
            }
        }
        out.push_back(
            vertex(v.x, v.y, v.depth, rgb, float(light), light > 0 ? float(direct / light) : 0.f, normal));
    }
    return out;
}
} // namespace prkos::paint
