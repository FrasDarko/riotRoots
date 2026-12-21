/// @file
/// @brief Aether's frame on the GPU: the passes `prkos::aether::planGpu` lists, run with SDL3 GPU.
/// @details `AetherGpu` takes what the CPU reference (`prkos::aether::renderReference`) takes, the target
/// plan, one frame's products, the obstacles' masks, the medium and the look, and makes the same
/// premultiplied linear HDR picture with its bloom share, pass by pass with the GLSL of
/// `prkosEngine/aether/shaders`:
///
/// | Pass | Shader | What it does |
/// | --- | --- | --- |
/// | splats | splat.vert + splat.frag | particles' light, instant density and occlusion; non-directional
/// sources | | inputs | transferInputs.comp | masks reduced to the transfer's cells, housings of directional
/// sources, T | | leaves, up, down, resolve (x, y) | rhrc*.comp | the light transfer (R-HRC) in both
/// orientations | | film | aetherFullscreen.vert + fogFilm.frag | the lit fog of every output pixel | |
/// layers | sprite.vert + sprite.frag, composite.frag | elements by layer and order, the film's halves |
///
/// Resources are made as the plan lists them, and the plan's aliasing is kept: a resource that shares the
/// memory of another one uses the same texture or buffer. What the CPU simulation owns comes in as data:
/// the medium's density (its persistent smoke) is uploaded into the density history, the masks into their
/// borrowed textures. So this renders a frame of the CPU simulation, as a game whose effects are simulated
/// on the CPU would; the medium's own GPU step (mediumStep.comp) and GPU particles (particleStep.comp) are
/// not run here, and the frame's notes say so.
///
/// Times: SDL3 GPU has no timestamp queries. With `timePasses` every pass is submitted on its own command
/// buffer and the time from its submission until its fence signals is measured on the CPU's steady clock:
/// the pass's GPU work plus the queue's latency, an upper bound of its GPU time, never a GPU timer. The
/// whole frame is also submitted once as one command buffer and timed the same way. Without
/// `timePasses` the frame is one submission and only its total is measured.
///
/// Differences from the CPU reference, all small and covered by the tolerance of its tests: images are half
/// floats; masks and coverage are 8-bit; atlases are sampled by the GPU's bilinear filter (the CPU clamps to
/// the cell's inset rectangle); the segments of a ribbon meet with flat ends where the CPU takes the
/// strongest of them; at most 16 directional sources get a housing (more are noted).
///
/// Not thread-safe; one owner calls it. It borrows the device, which must outlive it.
///
/// @code
///   using namespace prkos;
///   SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
///   render::AetherGpu gpu(device, assetRoot / "shaders" / "aether");
///   if (!gpu.ready()) { log(gpu.error()); }
///   render::AetherGpuFrame frame = gpu.render(plan, products, obstacles, &system.medium(), settings,
///                                             {.timePasses = true, .pictures = pictures});
///   // frame.reference.output: Grid<Paint>, as renderReference gives it; frame.passes: name and ms
/// @endcode
#pragma once
#include "prkos/aether/gpuPlan.hpp"
#include "prkos/aether/reference.hpp"

#include <SDL3/SDL.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace prkos::render {
/// @brief An atlas as the CPU reference reads it: premultiplied linear colour per pixel, row 0 at the top.
struct AetherPicture {
    int width = 0, height = 0;
    std::span<const aether::Rgba> texels{};
    std::uint64_t key = 0;               ///< Changes when the pixels do (the GPU copy is made again).
    std::shared_ptr<const void> owner{}; ///< Keeps the texels alive while the frame is made.
};
/// @brief Gives the pixels of an effect's texture; an empty picture draws its sprites as soft dots.
using AetherPictures = std::function<AetherPicture(const aether::EffectDefinition& effect, int texture)>;

struct AetherGpuOptions {
    bool timePasses = false; ///< Submit and time every pass on its own (see the file comment).
    bool readBack = true;    ///< Copy the output into `reference.output`.
    bool keepViews = false;  ///< Also read the transfer's images, the light and the film (as keepViews).
    AetherPictures pictures{};
};

/// @brief One measured submission: a pass or the whole frame.
struct AetherPassTime {
    std::string name;
    double ms = 0;      ///< Submission until its fence signalled, steady clock.
    int dispatches = 0; ///< Compute dispatches or draws in it.
};

struct AetherGpuFrame {
    /// The picture as `renderReference` gives it: `output` (when read back), `transferRan`, and with
    /// `keepViews` the transfer's emission, transmittance, coverage, instant density, the light and the film.
    aether::ReferenceFrame reference{};
    aether::GpuPlan plan{};
    std::vector<AetherPassTime> passes{}; ///< With `timePasses`: one per pass, in order.
    double frameMs = 0;                   ///< The whole frame as one submission.
    double uploadMs = 0;                  ///< Masks, density, splat and sprite lists (CPU time to record).
    double readBackMs = 0;                ///< Copying the output back (with `readBack`).
    std::uint64_t residentBytes = 0;      ///< Textures and buffers the runner holds for this plan.
    std::vector<std::string> notes{};     ///< What this frame left out, and why.
    bool ok = false;
    std::string error{};
};

class AetherGpu {
public:
    /// @param shaderFolder The compiled SPIR-V of Aether's shaders (`<assets>/shaders/aether`).
    AetherGpu(SDL_GPUDevice* device, std::filesystem::path shaderFolder);
    ~AetherGpu();
    AetherGpu(const AetherGpu&) = delete;
    AetherGpu& operator=(const AetherGpu&) = delete;

    /// @return Whether every pipeline was made; else `error()` says what failed.
    bool ready() const;
    const std::string& error() const;
    /// @return The device's driver and the adapter's name (for reports).
    std::string deviceName() const;

    /// @brief Make one frame (see the file comment). Blocks until the GPU has finished it.
    AetherGpuFrame render(const aether::TargetPlan& plan, const aether::FrameProducts& products,
                          const aether::Obstacles& obstacles, const aether::Medium* medium,
                          const aether::ReferenceSettings& settings, const AetherGpuOptions& options = {});

    /// @brief Release every resource of the last plan (the pipelines stay).
    void releaseTargets();

private:
    struct State;
    std::unique_ptr<State> state;
};

/// @brief A GPU device of its own for Aether's passes, without a window (tests, tools, a preview worker).
/// @details Prefers a hardware adapter; `allowSoftware` also takes a software Vulkan driver such as
/// lavapipe (what the tests on machines without a GPU use). @return Null when there is none; `why` says
/// why.
SDL_GPUDevice* createAetherDevice(bool allowSoftware, std::string* why);
} // namespace prkos::render
