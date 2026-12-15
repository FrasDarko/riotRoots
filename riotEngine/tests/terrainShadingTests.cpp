// Checks terrain.frag against the terrain painter: a tile painted as its surface and lit on the GPU by the
// renderer (PainterlyRenderer::draw with a Backdrop) gives the picture paintTile() paints, to within the
// rounding of the surface, with the material and in Clay; the lamp brightens the rock near it and leaves
// the rest as it was.
//
//     terrain_shading_tests <terrain fixtures> <terrain material folder> <staged assets>
//
// It needs an SDL GPU device (no window) and exits with 77, skipped, without one.
#include "render/src/gpuResources.hpp"
#include "riot/procgen/terrain/description.hpp"
#include "riot/procgen/terrain/scene.hpp"
#include "riot/procgen/terrainPaint/painter.hpp"
#include "riot/render/painterlyRenderer.hpp"

#include <SDL3/SDL.h>

#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <utility>

using namespace riot;
using namespace riot::paint;
namespace tp = riot::terrain::paint;

namespace {
int failures = 0;
void fail(const std::string& what) {
    ++failures;
    std::cerr << "FAIL " << what << '\n';
}
std::string readText(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot read " + path);
    }
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

constexpr int SIZE = 256; ///< The tile and the view, in pixels.

/// A tile's surface on the device, with its constants.
struct Uploaded {
    Texture geometry, light, material;
    TerrainShading shading;
    TerrainQuad quad() const {
        // 16 m square: with the camera of draw() one texel per pixel, texel centres on pixel centres
        return {nullptr, geometry.get(), light.get(), material.get(), &shading, {0, 0}, {16, 16}};
    }
};
Uploaded upload(SDL_GPUDevice* device, const tp::Surface& surface, const tp::PreparedScene& prepared) {
    Uploaded tile;
    size_t bytes = 0;
    const auto w = static_cast<Uint32>(surface.width), h = static_cast<Uint32>(surface.height);
    tile.geometry = uploadPixels(device, surface.geometry.data(), w, h,
                                 SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UNORM, 8, bytes);
    tile.light =
        uploadPixels(device, surface.light.data(), w, h, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, bytes);
    tile.material =
        uploadPixels(device, surface.material.data(), w, h, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, bytes);
    tile.shading = terrainShading(prepared);
    return tile;
}

/// The renderer drawing one tile over transparent black, read back: RGBA8, premultiplied.
std::vector<std::uint8_t> draw(PainterlyRenderer& painter, SDL_Renderer* renderer, const TerrainQuad& quad,
                               const Lamp& lamp) {
    const Viewport viewport{SIZE, SIZE, SIZE, SIZE};
    const Camera camera{{8, 8}, 1}; // 16 pixels per metre
    requireGpu(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0) && SDL_RenderClear(renderer), "Clear the target");
    Appearance look;
    look.lamp = lamp;
    painter.draw({}, camera, viewport, look, true, Backdrop{std::span(&quad, 1), {}});
    SDL_Surface* read = SDL_RenderReadPixels(renderer, nullptr);
    requireGpu(read != nullptr, "Read the target back");
    SDL_Surface* rgba = SDL_ConvertSurface(read, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(read);
    requireGpu(rgba != nullptr, "Convert the read back pixels");
    std::vector<std::uint8_t> pixels(static_cast<size_t>(SIZE) * SIZE * 4);
    for (int y = 0; y < SIZE; y++) {
        std::copy_n(static_cast<const std::uint8_t*>(rgba->pixels) + static_cast<size_t>(y) * rgba->pitch,
                    SIZE * 4, pixels.data() + static_cast<size_t>(y) * SIZE * 4);
    }
    SDL_DestroySurface(rgba);
    return pixels;
}

/// The GPU's picture of a tile against the painter's, on the pixels the rock covers fully.
void compare(const std::string& what, const tp::Image& picture, const std::vector<std::uint8_t>& lit) {
    size_t covered = 0, close = 0;
    double sum = 0, worst = 0;
    for (size_t i = 0; i < lit.size(); i += 4) {
        if (picture.rgba[i + 3] < 255) {
            continue;
        }
        covered++;
        double off = 0;
        for (size_t c = 0; c < 3; c++) {
            off = std::max(off, std::abs(double(lit[i + c]) - picture.rgba[i + c]));
        }
        sum += off;
        worst = std::max(worst, off);
        close += off <= 3;
    }
    const double mean = sum / double(std::max<size_t>(1, covered)),
                 share = double(close) / double(std::max<size_t>(1, covered));
    std::cout << what << ": " << covered << " pixels, mean difference " << mean << ", largest " << worst
              << ", within 3: " << 100 * share << "%\n";
    if (covered < size_t(SIZE) * SIZE / 4) {
        fail(what + ": the tile shows too little rock to compare");
    }
    if (mean > .6 || share < .995) {
        fail(what + ": the GPU's picture differs from the painter's");
    }
}

/// With the lamp over the rock, the rock near it is brighter, and beyond its reach unchanged.
void checkLamp(const std::vector<std::uint8_t>& dark, const std::vector<std::uint8_t>& lit,
               const tp::Image& picture, const Lamp& lamp) {
    double near = 0, nearLit = 0;
    size_t changedFar = 0;
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            const size_t i = (static_cast<size_t>(y) * SIZE + static_cast<size_t>(x)) * 4;
            if (picture.rgba[i + 3] < 255) {
                continue;
            }
            const double metres =
                std::hypot((x + .5) / 16 - lamp.position.x, (y + .5) / 16 - lamp.position.y);
            const auto luma = [i](const std::vector<std::uint8_t>& p) {
                return .299 * p[i] + .587 * p[i + 1] + .114 * p[i + 2];
            };
            if (metres < 1) {
                near += luma(dark);
                nearLit += luma(lit);
            } else if (metres > lamp.reachM) {
                changedFar +=
                    !std::equal(dark.begin() + long(i), dark.begin() + long(i) + 4, lit.begin() + long(i));
            }
        }
    }
    std::cout << "lamp: rock within 1 m " << (near > 0 ? nearLit / near : 0) << " times as bright\n";
    if (!(nearLit > near * 1.1)) {
        fail("the lamp does not brighten the rock near it");
    }
    if (changedFar != 0) {
        fail("the lamp changes " + std::to_string(changedFar) + " pixels beyond its reach");
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr
            << "usage: terrain_shading_tests <terrain fixtures> <terrain material folder> <staged assets>\n";
        return 2;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cout << "skipped: no video (" << SDL_GetError() << ")\n";
        return 77;
    }
    SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
    if (!device) {
        std::cout << "skipped: no SDL GPU device (" << SDL_GetError() << ")\n";
        SDL_Quit();
        return 77;
    }
    int status = 0;
    try {
        const nlohmann::json document =
            nlohmann::json::parse(readText(std::string(argv[1]) + "/golden/reference_s37.json"));
        const terrain::Description description = terrain::fromJson(document.at("terrain").dump());
        const terrain::scene::Scene sceneData = terrain::scene::build(description, terrain::scene::Options{});
        const tp::Descriptor descriptor =
            tp::parseDescriptor(readText(std::string(argv[2]) + "/material.jsonc"));
        const tp::Texture detail = tp::bakeDetail(256), facets = tp::bakeFacets(256);
        const tp::Material material = tp::compile(descriptor, &detail, &facets);
        const tp::PreparedScene withMaterial = tp::prepare(sceneData, &material),
                                clay = tp::prepare(sceneData, nullptr);

        SDL_Renderer* renderer = SDL_CreateGPURenderer(device, nullptr);
        requireGpu(renderer != nullptr, "Create the compositor");
        SDL_Texture* target =
            SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, SIZE, SIZE);
        requireGpu(target != nullptr && SDL_SetRenderTarget(renderer, target), "Create the target");
        {
            PainterlyRenderer painter(device, renderer, argv[3]);
            tp::PaintContext context;
            const auto check = [&](const std::string& what, const tp::PreparedScene& prepared, tp::Mode mode,
                                   double x, double y, double scale) {
                tp::TileRequest request{x, y, SIZE / scale, SIZE / scale, scale, mode};
                tp::Image picture;
                tp::Surface surface;
                tp::paintTile(prepared, request, context, picture);
                tp::paintSurface(prepared, request, context, surface);
                const Uploaded tile = upload(device, surface, prepared);
                const auto lit = draw(painter, renderer, tile.quad(), {});
                compare(what, picture, lit);
                return std::pair{picture, lit};
            };
            const auto [picture, lit] = check("material", withMaterial, tp::Mode::Material, 384, 64, 1);
            check("clay", clay, tp::Mode::Clay, 256, 128, .5);

            // the lamp, on the material's tile again
            tp::TileRequest request{384, 64, SIZE, SIZE, 1};
            tp::Surface surface;
            tp::paintSurface(withMaterial, request, context, surface);
            const Uploaded tile = upload(device, surface, withMaterial);
            Lamp lamp;
            lamp.position = {8, 10.5}; // over the rock
            lamp.strength = 1;
            checkLamp(lit, draw(painter, renderer, tile.quad(), lamp), picture, lamp);
        }
        SDL_DestroyTexture(target);
        SDL_DestroyRenderer(renderer);
    } catch (const std::exception& failure) {
        std::cerr << "FAIL " << failure.what() << '\n';
        status = 1;
    }
    SDL_DestroyGPUDevice(device);
    SDL_Quit();
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    return status;
}
