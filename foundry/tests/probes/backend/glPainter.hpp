/// @file
/// @brief Isolated OpenGL 3.3 Core comparison on the SDL video thread.
#pragma once
#include "prkos/render/painterlyRenderer.hpp"
#include <SDL3/SDL.h>
namespace evaluation {
/// @brief Draw-path ablations for attributing costs. Full, Batch and Chunks use the complete material shader.
enum class Work {
    Full,
    Chunks,
    Batch,
    ClearOnly,
    MaskOnly,
    SwitchOnly,
    UniformOnly,
    BindOnly,
    EmptyDraw,
    Flat
};
/// @brief Wall milliseconds except gpuMs, measured by the device's elapsed-time query when available.
struct Sample {
    prkos::paint::RenderStats render;
    double gpuMs{-1}, compositionMs{}, drainMs{}, indexMs{};
    size_t chunkTests{}, chunkBytes{};
};
/// @brief Exclusive owner of one isolated context and its bounded textures, targets and working mesh.
/// @details The borrowed OpenGL window and SDL video subsystem must outlive this object.
/// Input frames contain translations of one immutable assembly, with rear instances composited first.
class GlPainter {
public:
    /// @brief Create a core context and compile the staged production shader expressions.
    GlPainter(SDL_Window* window, const std::filesystem::path& assets);
    ~GlPainter();
    /// @brief Complete material and composition passes on offscreen RGBA8 targets.
    /// @param scene Nonempty ordered instances sharing one immutable geometry identity.
    /// @param camera World metres, positive Y down.
    /// @param view Pixel dimensions shared by the material and composition targets.
    /// @param look Explicit preview parameters, independent of time.
    /// @param work Instrumented command strategy. Only Full, Batch and Chunks are image comparisons.
    Sample draw(std::span<const prkos::paint::Instance> scene, const prkos::Camera& camera,
                const prkos::Viewport& view, const prkos::paint::Appearance& look, Work work);
    /// @brief Enable sample-passed queries for a single full-material assembly in verification captures.
    /// @return Mask fan and painted samples in the last such frame. Excludes the compositor.
    std::array<std::uint64_t, 2> countSamples(std::span<const prkos::paint::Instance> scene,
                                              const prkos::Camera& camera, const prkos::Viewport& view,
                                              const prkos::paint::Appearance& look);
    /// @brief Save the most recently completed composition. Verification only, outside timed frames.
    void capture(const std::filesystem::path& path) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace evaluation
