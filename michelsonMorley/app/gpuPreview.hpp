/// @file
/// @brief Aether's GPU passes for the preview and the Performance Lab.
/// @details The worker submits its own command buffers on the window's GPU device. Without a GPU
/// compositor it makes a separate device on first use. SDL renderer calls stay on the main thread.
/// One lock serialises the frames, so the preview and a lab series may both ask. A frame's
/// fence times are taken inside the lock and never include the wait for it. Textures come from the
/// `PictureCache` as the CPU reference reads them (premultiplied linear), keyed by path, colour space,
/// alpha and the bytes' hash, so a changed file is uploaded again.
///
/// When there is no device (no Vulkan driver, a GPU without the formats Aether writes) every GPU frame
/// fails with the reason and the run draws on the CPU reference, saying so; `status()` gives the reason
/// for the UI before anything is asked.
///
/// @code
///   using namespace michelsonMorley;
///   GpuPreview gpu(pictures, SDL_GetBasePath() / "assets/shaders/aether");
///   RunCallbacks calls{.images = pictures.probe(), .sampler = pictures.sampler(), .gpu = gpu.renderer()};
///   // a request with .renderer = Renderer::Gpu is now drawn by Aether's passes
/// @endcode
#pragma once
#include "studio/previewRun.hpp"
#include "view/pictures.hpp"

#include <filesystem>
#include <memory>
#include <string>

struct SDL_Renderer;

namespace michelsonMorley {
class GpuPreview {
public:
    /// @param shaderFolder Aether's compiled shaders (`<assets>/shaders/aether`).
    /// @param renderer Optional. Its device must outlive the preview, callbacks and pictures.
    GpuPreview(const view::PictureCache& pictures, std::filesystem::path shaderFolder,
               SDL_Renderer* renderer = nullptr);
    bool canPresent() const;

    /// @return The renderer for `RunCallbacks::gpu`; it shares this object's device and may outlive it.
    GpuRenderer renderer() const;
    /// @return "not started", the device's name, or why there is no GPU path.
    std::string status() const;
    /// @return Whether a device was made and Aether's pipelines are ready.
    bool ready() const;

private:
    struct State;
    std::shared_ptr<State> state;
};
} // namespace michelsonMorley
