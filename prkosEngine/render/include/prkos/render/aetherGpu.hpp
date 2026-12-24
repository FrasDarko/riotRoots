/// @file
/// @brief Aether's frame on the GPU: the passes `prkos::aether::planGpu` lists, run with SDL3 GPU.
/// @details `AetherGpu` takes what the CPU reference (`prkos::aether::renderReference`) takes, the target
/// plan, one frame's products, the obstacles' masks, the medium and the look, and makes the same
/// premultiplied linear HDR picture with its bloom share, pass by pass with the GLSL of
/// `prkosEngine/aether/shaders`:
///
/// - splats (splat.vert, splat.frag): particles' light, instant density and occlusion, and the
///   non-directional sources;
/// - inputs (transferInputs.comp): masks reduced to the transfer's cells, housings of directional sources;
/// - leaves, up, down, resolve, for x and y (rhrc*.comp): the light transfer (R-HRC) in both orientations;
/// - optionally, localLight.comp in place of R-HRC for at most four disc sources (harder shadows);
/// - film (aetherFullscreen.vert, fogFilm.frag): lit fog and optional box shadows at output resolution;
/// - layers (sprite.vert, sprite.frag, composite.frag) combine elements by layer and order with the film.
/// - optional display (bloomBox.comp, display.comp) writes a supplied RGBA8 texture for presentation.
///
/// Resources are made as the plan lists them, and the plan's aliasing is kept: a resource that shares the
/// memory of another one uses the same texture or buffer. What the CPU simulation owns comes in as data:
/// the medium's density (its persistent smoke) is uploaded into the density history, the masks into their
/// borrowed textures. So this renders a frame of the CPU simulation, as a game whose effects are simulated
/// on the CPU would. The medium's own step (velocity and density, mediumStep.comp) runs on its own in
/// `stepMedium`, from the state of a CPU `Medium` and the inputs of one fixed step; GPU particles
/// (particleStep.comp) are not run, and the frame's notes say so.
///
/// Times: SDL3 GPU has no timestamp queries. With `timePasses` every pass is submitted on its own command
/// buffer and the time from its submission until its fence signals is measured on the CPU's steady clock:
/// the pass's GPU work plus the queue's latency, an upper bound of its GPU time, never a GPU timer. The
/// whole frame is also submitted once as one command buffer and timed the same way. Without
/// `timePasses` the frame is one submission and only its total is measured.
///
/// Differences of the default R-HRC path from the CPU reference, covered by its tests: images are half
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
#include "prkos/aether/medium.hpp"
#include "prkos/aether/reference.hpp"

#include <SDL3/SDL.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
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

/// @brief Optional final pass over a linear scene. The caller owns the target and the device.
struct AetherGpuDisplay {
    /// Composite size. Normally RGBA8 UNORM with compute-write usage for opaque sRGB bytes.
    SDL_GPUTexture* target = nullptr;
    /// An immutable linear image of the same size, uploaded once per change. Empty uses the flat colour.
    std::shared_ptr<const aether::Grid<aether::Rgb>> backdrop{};
    aether::Rgb background{};
    float exposure = 1; ///< Linear multiplier.
    bool reinhard = true;
    float bloomStrength = 0;
    int bloomBoxRadius = 0; ///< Three separable box filters in pixels. Zero leaves bloom unblurred.
    /// Submit and return for same-device presentation. The next render waits before reusing targets
    /// except for an overlay, whose compositor owns frame pacing on the same queue.
    /// Reading pixels, keeping views or timing passes always waits for completion.
    bool deferWait = false;
    /// Blit the premultiplied layer directly into a colour target for a same-device compositor.
    /// No backdrop, exposure, bloom or display conversion is applied in this mode.
    bool overlay = false;
    /// Optional overlay colour target (RGBA16F, composite size) for Front groups only.
    /// The caller can then mask the rear image once at display resolution.
    SDL_GPUTexture* foreground = nullptr;
    /// The overlay target is a composite-sized RGBA16F colour attachment. Allow drawing directly
    /// into it when no readback or diagnostic views need the two internal outputs.
    bool directOverlay = false;
};

/// @brief Opaque rectangle in plane metres. The local positive x axis is a unit vector.
struct AetherShadowBox {
    WorldPoint centre{}, halfSize{}, axis{1, 0};
};
inline constexpr std::size_t maxShadowBoxes = 8;

struct AetherGpuOptions {
    bool timePasses = false; ///< Submit and time every pass on its own (see the file comment).
    bool readBack = true;    ///< Copy the output into `reference.output`.
    bool keepViews = false;  ///< Also read the transfer's images, the light and the film (as keepViews).
    bool temporal = false;   ///< Stabilise coarse R-HRC lighting during playback.
    bool cameraCut = false;
    bool reuseLighting = false; ///< Live view only. Diagnostics and pass timing always recompute.
    aether::ShadowMethod shadows = aether::ShadowMethod::Rhrc; ///< Requested light transfer strategy.
    /// Optional complete geometry of the light mask, borrowed for this call. With local lights in
    /// uniform fog the film can resolve these shadows per output pixel. Null uses the usual grid.
    std::optional<std::span<const AetherShadowBox>> shadowBoxes{};
    AetherPictures pictures{};
    AetherGpuDisplay display{};
    /// Optional gain and ceiling for the persistent smoke upload. Leave the simulation unchanged.
    float smokeScale = 1, smokeCeiling = 65504;
    /// Optional smoke from an independent preview on the same lattice. Never changes simulation state.
    const aether::Medium* extraSmoke = nullptr;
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
    double frameMs = 0;                   ///< Submission to completion. Unmeasured with a deferred wait.
    double uploadMs = 0;                  ///< Masks, density, splat and sprite lists (CPU time to record).
    double readBackMs = 0;                ///< Copying the output back (with `readBack`).
    std::uint64_t residentBytes = 0;      ///< Textures and buffers the runner holds for this plan.
    std::size_t maskUploadBytes = 0;      ///< R8 mask texels uploaded this frame, including any border.
    std::vector<std::string> notes{};     ///< What this frame left out, and why.
    bool ok = false;
    bool temporalApplied = false; ///< History was available for per-cell rejection.
    bool lightingReused = false;  ///< The previous frame supplied the identical light and coverage.
    aether::ShadowMethod shadows = aether::ShadowMethod::Rhrc; ///< Selected strategy, also on reuse.
    bool fallback = false;     ///< An explicitly requested strategy could not handle the frame.
    bool pixelShadows = false; ///< Visibility evaluated at the output resolution in the film.
    std::string error{};
};

/// @brief What one fixed step gives the medium (`EffectSystem::lastMediumStep` gives the last one).
struct AetherMediumInputs {
    double dt = 1. / 60;
    double time = 0; ///< The system's time at the end of the step.
    std::span<const aether::MediumPush> pushes{};
    std::span<const aether::DensitySplat> sources{};
    const aether::CoverageMask* walls = nullptr;
    /// Cells of the step per cell of the medium, along each axis, over the medium's own areas. 1 repeats
    /// the CPU step; 2 is a GPU budget's grid (the planner gives the CPU medium half its cells), which
    /// starts from the medium's fields as the GPU's bilinear filter reads them.
    int scale = 1;
};

/// @brief One medium step on the GPU.
struct AetherMediumStep {
    aether::Grid<float> density{};   ///< Dynamic density after the step (with `readBack`).
    aether::Grid<math::Vec2> flow{}; ///< The step's velocity, walls applied (with `readBack`).
    aether::GridSize densitySize{}, velocitySize{};
    double ms = 0;                        ///< Both passes as one submission.
    std::vector<AetherPassTime> passes{}; ///< With `timePasses`: velocity, density.
    double uploadMs = 0, readBackMs = 0;
    std::vector<std::string> notes{};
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

    /// @brief One fixed step of the medium on the GPU (mediumStep.comp: velocity, then density), from the
    /// state of `from` (its pushes and dynamic density) with the inputs of one step, as `Medium::step`
    /// takes them. Blocks until the GPU has finished it.
    AetherMediumStep stepMedium(const aether::Medium& from, const AetherMediumInputs& in,
                                const AetherGpuOptions& options = {});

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
