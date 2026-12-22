/// @file
/// @brief Construction editor state. Call open() on a recipe or edit recipe and call draw().
#pragma once
#include "prkos/procgen/construction/library.hpp"
#include "prkos/render/flowerMaterials.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/sokrat/scaleSteps.hpp"
#include "studio/navigation.hpp"
#include <SDL3/SDL.h>
#include <future>
#include <optional>

namespace nursery {
namespace build = prkos::construction;
bool splineControls(build::Recipe& recipe);

bool pigmentControls(build::Recipe& recipe);
bool ruffleControls(build::Ruffle& ruffle);
bool lobeControls(build::Lobes& lobes);
class Parts : public prkos::paint::FlowerMaterials {
public:
    using FlowerMaterials::FlowerMaterials;
    bool enabled = false, guides = true;
    int detail = 0, shown = 0;
    float sun = .8f;
    Navigation camera;
    build::Recipe recipe;
    std::filesystem::path path;

    void open(const std::filesystem::path& source);
    void draw(float width, float height);

private:
    int requestedTier = 0, currentTier = 0;
    void prepare(int tier);
    SDL_Texture* render(int w, int h, double scale, int lod);
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> front{nullptr, SDL_DestroyTexture},
        secondary{nullptr, SDL_DestroyTexture};
    prkos::paint::ModelHandle full{}, coarse{};
    prkos::sokrat::ScaleSteps steps;
    std::optional<build::Recipe> current;
    build::Recipe requested;
    build::Prepared cache;
    int dragging = -1;
    std::future<build::Prepared> worker;
    build::Recipe currentKey;
};
} // namespace nursery
