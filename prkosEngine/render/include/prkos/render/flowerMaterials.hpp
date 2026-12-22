/// @file
/// @brief Shared surface assets and bounded map cache for close-up flowers.
/// @code
///   prkos::paint::FlowerMaterials surfaces(gpu, screen, assets);
///   surfaces.ensureAssets();
///   surfaces.beginMaps();
/// @endcode
#pragma once
#include "prkos/procgen/vegetation/mapCache.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include <SDL3/SDL.h>
namespace prkos::paint {
namespace build = prkos::construction;
bool sameMesh(const build::Recipe& a, const build::Recipe& b);
/// Construct on the render thread. Call ensureAssets once, then beginMaps before each batch.
class FlowerMaterials {
public:
    FlowerMaterials(SDL_GPUDevice* gpu, SDL_Renderer* screen, const std::filesystem::path& folder);
    bool wait = false;
    build::Library library;
    std::vector<build::Material> materials;
    void ensureAssets();
    void beginMaps() {
        maps.beginFrame();
    }
    void bindMaps(prkos::paint::ModelInstance& instance, const build::Recipe& key, double pixels,
                  double sharedPixels = 0);
    size_t mapBytes() const {
        return maps.bytes();
    }
    size_t mapCount() const {
        return maps.count();
    }
    prkos::paint::PainterlyRenderer& models() {
        return *painter;
    }
    const build::Tone& textureTone() const {
        return tone;
    }
    bool hasGpu() const {
        return device != nullptr;
    }

    bool pending() const {
        return maps.pendingBake();
    }

protected:
    SDL_GPUDevice* device;
    SDL_Renderer* renderer;
    std::filesystem::path assets;
    std::unique_ptr<prkos::paint::PainterlyRenderer> painter;

    build::Tone tone;
    vegetation::MapCache maps;
};
} // namespace prkos::paint
