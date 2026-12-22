/// @file
/// @brief Construction editor state. Call open() on a recipe or edit recipe and call draw().
#pragma once
#include "prkos/procgen/construction/library.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/sokrat/scaleSteps.hpp"
#include "studio/maps.hpp"
#include "studio/navigation.hpp"
#include <SDL3/SDL.h>
#include <future>
#include <optional>

namespace nursery {
namespace build = prkos::construction;
bool splineControls(build::Recipe& recipe);
bool sameMesh(const build::Recipe& a, const build::Recipe& b);
bool pigmentControls(build::Recipe& recipe);
bool ruffleControls(build::Ruffle& ruffle);
bool lobeControls(build::Lobes& lobes);
class Parts {
public:
    Parts(SDL_GPUDevice* gpu, SDL_Renderer* renderer, const std::filesystem::path& assets);
    bool enabled = false, guides = true, wait = false;
    int detail = 0, shown = 0;
    float sun = .8f;
    Navigation camera;
    build::Recipe recipe;
    build::Library library;
    std::vector<build::Material> materials;
    std::filesystem::path path;

    void open(const std::filesystem::path& source);
    void draw(float width, float height);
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

private:
    int requestedTier = 0, currentTier = 0;
    void prepare(int tier);
    SDL_Texture* render(int w, int h, double scale, int lod);
    SDL_GPUDevice* device;
    SDL_Renderer* renderer;
    std::filesystem::path assets;
    std::unique_ptr<prkos::paint::PainterlyRenderer> painter;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> front{nullptr, SDL_DestroyTexture},
        secondary{nullptr, SDL_DestroyTexture};
    prkos::paint::ModelHandle full{}, coarse{};
    prkos::sokrat::ScaleSteps steps;
    build::Tone tone;
    std::optional<build::Recipe> current;
    build::Recipe requested;
    build::Prepared cache;
    int dragging = -1;
    std::future<build::Prepared> worker;
    build::Recipe currentKey;
    MapCache maps;
};
} // namespace nursery
