/// @file
/// @brief Orthographic SDL GPU plant preview with a static mesh and per-frame joint uniforms.
/// @code
///   prkos::paint::PlantPreview preview(device, renderer, assets);
///   preview.upload(mesh);
///   SDL_Texture* image = preview.draw(pose, 600, 500, 300, 450, 260);
/// @endcode
#pragma once
#include "prkos/procgen/vegetation/plant.hpp"
#include <SDL3/SDL.h>
#include <filesystem>
#include <memory>

namespace prkos::paint {
/// @brief The borrowed renderer and its device must outlive the preview. Main thread only.
class PlantPreview {
public:
    PlantPreview(SDL_GPUDevice* device, SDL_Renderer* renderer, const std::filesystem::path& assets);
    ~PlantPreview();
    /// @brief Replace the static vertex buffer after an edit.
    void upload(const vegetation::Mesh& mesh);
    /// @return Borrowed transparent texture until the next draw. Root in pixels from top left.
    SDL_Texture* draw(const vegetation::Pose& pose, int width, int height, float x, float y,
                      float pixelsPerMetre);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace prkos::paint
