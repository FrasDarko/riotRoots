#include "prkos/render/buildingVertices.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::paint {
namespace ochre = terrain::paint::ochre;
namespace {
// `direct` of the light `rgb` was lit with is the sun's.
std::array<std::uint8_t, 4> bytes(const std::array<float, 3>& rgb, float direct) {
    const auto byte = [](float c) { return std::uint8_t(std::lround(std::clamp(c, 0.f, 1.f) * 255)); };
    return {byte(rgb[0]), byte(rgb[1]), byte(rgb[2]), byte(direct)};
}
} // namespace

std::vector<BuildingVertex> buildingVertices(const buildings::Mesh& mesh, const std::array<float, 3>& sun) {
    std::vector<BuildingVertex> out;
    out.reserve(mesh.vertices.size());
    for (const auto& v : mesh.vertices) {
        out.push_back(
            {v.x, v.y, v.depth, bytes(buildings::neutralColour(v, sun), buildings::directShare(v, sun))});
    }
    return out;
}

std::vector<BuildingVertex> buildingVertices(const buildings::Mesh& mesh, const std::array<float, 3>& sun,
                                             std::span<const terrainContact::ShellVertex> shell,
                                             const ochre::LinearPalette& palette) {
    std::vector<BuildingVertex> out;
    out.reserve(shell.size());
    for (const auto& v : shell) {
        std::array<float, 3> rgb{};
        double light = 0, direct = 0;
        for (size_t k = 0; k < 3; ++k) { // the light of the triangle, as it would be interpolated over it
            if (v.weights[k] == 0) {
                continue;
            }
            const auto& corner = mesh.vertices[v.triangle + k];
            const auto c = buildings::neutralColour(corner, sun);
            for (size_t channel = 0; channel < 3; ++channel) {
                rgb[channel] += v.weights[k] * c[channel];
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
        out.push_back({v.x, v.y, v.depth, bytes(rgb, light > 0 ? float(direct / light) : 0.f)});
    }
    return out;
}
} // namespace prkos::paint
