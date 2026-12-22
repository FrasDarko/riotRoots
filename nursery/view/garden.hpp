/// @file
/// @brief Shared-scale plant plots. Call garden.draw(studio, width, height) inside an ImGui window.
#pragma once
#include "prkos/render/plant.hpp"
#include "studio/studio.hpp"
#include "view/meadow.hpp"

namespace nursery {
class Garden {
public:
    Garden(SDL_GPUDevice* device, SDL_Renderer* renderer, const std::filesystem::path& assets);
    void draw(Studio& studio, float width, float height);
    bool axes = false, capsules = false, sectors = false, shadow = true, grid = true, focus = false,
         reference = false;
    float zoom = 1;
    Meadow meadow;

private:
    std::array<std::unique_ptr<prkos::paint::PlantPreview>, 4> previews;
    std::uint64_t uploaded = 0;
};
} // namespace nursery
