#include "lampSet.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace prkos::paint {
namespace {
constexpr int tilePixels = 128;
/// As many lights as one draw of lampBody.vert takes.
constexpr size_t bodiesPerDraw = 64;
} // namespace

LampSet::LampSet(SDL_GPUDevice* gpu, const std::filesystem::path& shaders, SDL_GPUTextureFormat depth)
    : device(gpu),
      body(canvasPipeline(
          gpu, loadShader(gpu, shaders / "lampBody.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1).get(),
          loadShader(gpu, shaders / "lampBody.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1).get(), depth,
          true)) {}

void LampSet::choose(std::span<const Lamp> candidates, double rise, const Bounds& view) {
    channels.clear();
    ranked.clear();
    for (const Lamp& lamp : candidates) {
        if (lamp.strength <= 0 || lamp.reachM <= 0) {
            continue;
        }
        const auto p = lamp.position;
        const double half = lamp.stripLengthM / 2;
        const double dx = std::max({view.left - p.x - half, p.x - half - view.right, 0.});
        const double dy = std::max({view.top - p.y, p.y - view.bottom, 0.});
        const double outside = std::max(dx, dy / std::hypot(1., rise)) / lamp.reachM;
        if (outside >= 1.) {
            continue;
        }
        const double x = std::max(std::abs(p.x - (view.left + view.right) * .5) - half, 0.);
        const double y = p.y - (view.top + view.bottom) * .5;
        const double power = lamp.strength * std::ranges::max(lamp.colour);
        ranked.push_back({&lamp, power * (1. - outside) * (1. - outside) / (1. + x * x + y * y)});
    }
    if (ranked.size() > maxLamps) {
        std::partial_sort(ranked.begin(), ranked.begin() + maxLamps + 1, ranked.end(),
                          [](const auto& a, const auto& b) { return a.weight > b.weight; });
    }
    const double cutoff = ranked.size() > maxLamps ? ranked[maxLamps].weight : 0.;
    for (size_t i = 0; i < std::min(ranked.size(), maxLamps); ++i) {
        channels.push_back(*ranked[i].lamp);
        const double t = cutoff == 0 ? 1 : std::clamp((1. - cutoff / ranked[i].weight) * 3., 0., 1.);
        shadowWeights[i] = float(t * t * (3. - 2. * t));
    }
}

void LampSet::upload(SDL_GPUCommandBuffer* cmd, const Camera& camera, const Viewport& viewport,
                     const LevelDepths& level) {
    depths = level;
    columns = 0;
    if (ranked.size() <= maxLamps) {
        if (!tileRows) {
            tileRows = meshBuffer(device, sizeof(Row), SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
        }
        return;
    }
    const auto tilesOver = [](int pixels) { return (pixels + tilePixels - 1) / tilePixels; };
    columns = tilesOver(viewport.pixelWidth);
    const int rows = tilesOver(viewport.pixelHeight);
    const double ppm = camera.pixelsPerMeter(viewport);
    const auto edge = [](double x, int end) {
        return int(std::clamp(std::floor(x / tilePixels), 0., double(end)));
    };
    bins.resize(size_t(columns) * size_t(rows));
    for (auto& bin : bins) {
        bin.clear();
    }
    for (size_t i = maxLamps; i < ranked.size(); ++i) {
        const Lamp& lamp = *ranked[i].lamp;
        const auto at = camera.project(lamp.position, viewport);
        const double half = lamp.stripLengthM / 2;
        const double rx = (lamp.reachM + half) * ppm, ry = lamp.reachM * ppm * std::hypot(1., level.rise);
        const int x0 = edge(at.x - rx, columns), x1 = edge(at.x + rx, columns - 1);
        const int y0 = edge(at.y - ry, rows), y1 = edge(at.y + ry, rows - 1);
        const auto& c = lamp.colour;
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                auto& bin = bins[size_t(y * columns + x)];
                bin.push_back({float(at.x), float(at.y), extent(lamp), lamp.reachM});
                bin.push_back(
                    {c[0] * lamp.strength, c[1] * lamp.strength, c[2] * lamp.strength, depth(lamp)});
                bin.push_back(cone(lamp));
            }
        }
    }
    size_t count = bins.size();
    for (const auto& bin : bins) {
        count += bin.size();
    }
    requireGpu(count <= UINT32_MAX / sizeof(Row), "Lamp tile list too large");
    const auto bytes = Uint32(count * sizeof(Row));
    if (bytes > capacity) {
        const auto larger = bytes > (1u << 30) ? bytes : std::bit_ceil(bytes);
        tileRows = meshBuffer(device, larger, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = larger;
        staging = {SDL_CreateGPUTransferBuffer(device, &info), {device}};
        requireGpu(bool(staging), "Create lamp tile upload");
        capacity = larger;
    }
    auto* data = static_cast<Row*>(SDL_MapGPUTransferBuffer(device, staging.get(), true));
    requireGpu(data != nullptr, "Map lamp tile upload");
    size_t first = bins.size();
    for (size_t i = 0; i < bins.size(); ++i) {
        const auto& bin = bins[i];
        data[i] = {std::bit_cast<float>(Uint32(first)), std::bit_cast<float>(Uint32(first + bin.size())),
                   float(1 / ppm), 0};
        std::ranges::copy(bin, data + first);
        first += bin.size();
    }
    SDL_UnmapGPUTransferBuffer(device, staging.get());
    const SDL_GPUTransferBufferLocation src{staging.get(), 0};
    const SDL_GPUBufferRegion dst{tileRows.get(), 0, bytes};
    auto* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_UploadToGPUBuffer(copy, &src, &dst, true);
    SDL_EndGPUCopyPass(copy);
}

float LampSet::extent(const Lamp& lamp) {
    return float(lamp.bodyM > 0 ? -lamp.bodyM : lamp.stripLengthM / 2);
}
LampSet::Row LampSet::cone(const Lamp& lamp) {
    const auto& d = lamp.direction;
    return {d[0], d[1], d[2], lamp.apertureRad > 0 ? std::cos(lamp.apertureRad / 2) : -1.f};
}

std::array<float, 36> LampSet::block(WorldPoint offset) const {
    std::array<float, 36> rows{float(depths.rise), float(1 / depths.unitsPerMetre), float(channels.size()),
                               float(columns)};
    for (size_t i = 0; i < channels.size(); ++i) {
        const Lamp& lamp = channels[i];
        float* at = &rows[4 + 8 * i];
        at[0] = float(lamp.position.x - offset.x);
        at[1] = float(lamp.position.y - offset.y);
        at[2] = depth(lamp);
        at[3] = lamp.reachM;
        for (size_t c = 0; c < 3; ++c) {
            at[4 + c] = lamp.colour[c] * lamp.strength;
        }
        at[7] = shadowWeights[i];
    }
    return rows;
}

std::array<float, 16> LampSet::cones() const {
    std::array<float, 16> rows{};
    for (size_t i = 0; i < channels.size(); ++i) {
        std::ranges::copy(cone(channels[i]), rows.begin() + std::ptrdiff_t(4 * i));
    }
    return rows;
}

LampSet::Row LampSet::halves() const {
    Row row{};
    for (size_t i = 0; i < channels.size(); ++i) {
        row[i] = extent(channels[i]);
    }
    return row;
}

bool LampSet::belongs(const Lamp& lamp, Bodies which) {
    const bool behind = lamp.depthM > 0 && lamp.carrier < 0;
    return lamp.seen && behind == (which == Bodies::Behind);
}

bool LampSet::any(Bodies which) const {
    return std::ranges::any_of(ranked, [&](const Ranked& r) { return belongs(*r.lamp, which); });
}

void LampSet::drawBodies(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, Bodies which,
                         const Camera& camera, const Viewport& viewport, const LatticeView& lattice,
                         bool halos) const {
    const double ppm = camera.pixelsPerMeter(viewport);
    SDL_BindGPUGraphicsPipeline(pass, body.get());
    SDL_BindGPUFragmentSamplers(pass, 0, &lattice.depth, 1);
    std::array<float, 12> seen{};
    std::ranges::copy(lattice.frame, seen.begin());
    seen[8] = float(ppm);
    seen[9] = halos ? 1.f : 0.f;
    if (which == Bodies::InFront) {
        seen[3] = 0; // nothing covers them
    }
    SDL_PushGPUFragmentUniformData(cmd, 0, seen.data(), sizeof(seen));
    std::array<float, 8 + 12 * bodiesPerDraw> placed{float(camera.center.x), float(camera.center.y),
                                                     float(2 * ppm / viewport.pixelWidth),
                                                     float(-2 * ppm / viewport.pixelHeight), float(ppm)};
    size_t count = 0;
    const auto draw = [&] {
        if (count > 0) {
            SDL_PushGPUVertexUniformData(cmd, 0, placed.data(), sizeof(placed));
            SDL_DrawGPUPrimitives(pass, 6, Uint32(count), 0, 0);
            count = 0;
        }
    };
    for (const Ranked& entry : ranked) {
        const Lamp& lamp = *entry.lamp;
        if (!belongs(lamp, which)) {
            continue;
        }
        float* at = &placed[8 + 12 * count];
        at[0] = float(lamp.position.x);
        at[1] = float(lamp.position.y);
        at[2] = float(lamp.stripLengthM / 2);
        // A lamp that shines one way is seen as a smaller lens.
        at[3] = lamp.apertureRad > 0 ? .04f : .06f;
        std::ranges::copy(lamp.colour, at + 4);
        at[7] = lamp.strength;
        // What lies within a tenth of a metre in front of it, such as the wall it is fixed to, does not cover
        // it.
        at[8] = depth(lamp) - float(.1 * depths.unitsPerMetre);
        if (++count == bodiesPerDraw) {
            draw();
        }
    }
    draw();
}
} // namespace prkos::paint
