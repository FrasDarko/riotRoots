/// @file
/// @brief Draws an Aether backdrop (prkos/aether/backdrop.hpp) behind everything, in one pass over the
/// window.
/// @details The pictures are painted on worker threads. A new backdrop replaces the earlier one once all its
/// pictures are there, and only pictures whose recipe changed are painted, so a file can be edited while a
/// game runs: numbers and colours act in the next frame, a new recipe after a moment.
///
/// @code
///   prkos::render::BackdropRenderer sky(gpu, compositor, assets / "shaders");
///   sky.show(*prkos::aether::parseBackdrop(text).backdrop);
///   sky.finish();                                   // while loading: wait for the pictures
///   sky.draw({.centre = camera.center, ...}, viewport.pixelHeight);     // first thing in every frame
/// @endcode
#pragma once
#include "prkos/aether/backdrop.hpp"

#include <SDL3/SDL.h>

#include <filesystem>
#include <memory>

namespace prkos::render {
/// @brief Main thread only. The device and the compositor must outlive it.
class BackdropRenderer {
public:
    BackdropRenderer(SDL_GPUDevice* device, SDL_Renderer* compositor, const std::filesystem::path& shaders);
    ~BackdropRenderer();
    /// @brief Show this backdrop as soon as its pictures are painted. Until the first is ready there is
    /// nothing to draw.
    void show(aether::BackdropDefinition backdrop);
    /// @brief Wait for the pictures of the last show().
    void finish();
    /// @brief Cover the compositor's target with the backdrop. @return False when there is none yet.
    /// @throws std::runtime_error when the GPU refuses.
    bool draw(const aether::BackdropView& view, int pixelHeight);
    /// @return GPU memory of the pictures, bytes.
    std::size_t textureBytes() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace prkos::render
