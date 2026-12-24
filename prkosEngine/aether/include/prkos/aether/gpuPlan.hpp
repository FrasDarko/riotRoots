/// @file
/// @brief Aether's GPU work as data: passes, resources, formats, dispatch sizes, lifetimes and memory.
/// @details Aether stays head-less, so the GPU side is planned here, as data: `prkos::render::AetherGpu`
/// (`prkos/render/aetherGpu.hpp`) makes the resources and runs the passes in this order with the GLSL in
/// `aether/shaders/`. Nothing in this file talks to a GPU.
///
/// A frame's passes, in order (`planGpu` lists only those the plan needs):
///
/// | Pass | Shader | Reads | Writes |
/// | --- | --- | --- | --- |
/// | births | particleStep.comp (mode 0) | births, emitter params | particles, free list, alive B |
/// | particles | particleStep.comp (mode 1) | velocity (last), wall mask, params, alive A | the same |
/// | velocity | mediumStep.comp (mode 0) | push (last), wall mask | push, velocity |
/// | density | mediumStep.comp (mode 1) | density (last), velocity, wall mask | density |
/// | splats | splat.vert / splat.frag | splat list | emission, instant density, occlusion |
/// | inputs | transferInputs.comp | density, instant density, occlusion, light mask | emission, T, coverage |
/// | leaves, up, down, resolve | rhrc*.comp, per orientation | emission, transmittance | records, light |
/// | local lights (alternative to R-HRC) | localLight.comp | transmittance, discs | light |
/// | film | fogFilm.frag | density, instant density, light, coverage, masks | film |
/// | layers | sprite.vert / sprite.frag, composite.frag | sprite list, atlases, film, front mask | composite,
/// bloom |
///
/// The layers pass builds the output back to front, as `composeLayers` does: each ordered group of soft
/// elements is drawn into `soft` and laid on (composite.frag, mode 0), the film's halves go between the
/// layers (modes 1 and 2, or mode 3 together), and sharp elements go onto the output. GPU particles are not
/// drawn yet: their colours and sizes over life would need the curves on the GPU (README.md, "Not yet").
///
/// The transfer uses one storage buffer for the up levels and two for the down pass. Each 16-byte
/// record holds two RGB values as half floats and transmittance or measure as a float. The budget and
/// GPU use the same `transferBuffers` layout. The two orientations run one after the other and share
/// all three. Buffers whose lifetimes within the frame do not overlap share memory (`aliasOf`).
///
/// GPU particles carry only visual consequences (AETHER_03): `gpuEligible` says which emitters may be
/// simulated there. Their births are planned on the CPU (`GpuBirthBatch`): the CPU decides when and how
/// many, by the same fixed steps and the same ordinals, and the GPU draws each particle's random values
/// from (seed, emitter, ordinal, purpose) with `aetherRandom.glsl`, so the two agree on the timeline.
///
/// @code
///   using namespace prkos::aether;
///   GpuPlan gpu = planGpu(plan, 65536);
///   for (const GpuPass& pass : gpu.passes) { runner.run(pass); }     // the renderer's side: AetherGpu
///   std::uint64_t bytes = gpu.bytes;                                 // after aliasing
/// @endcode
#pragma once
#include "prkos/aether/definition.hpp"
#include "prkos/aether/quality.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::aether {
/// Requested strategy for shadows in the medium. Auto chooses a supported method per frame.
/// The engine owns capability checks. A content or UI choice never discards incompatible sources.
enum class ShadowMethod { Automatic, Rhrc, Local };
struct ShadowChoice {
    ShadowMethod method;
    const char* key;
    const char* label;
};
inline constexpr std::array shadowMethods{ShadowChoice{ShadowMethod::Automatic, "auto", "Automatic"},
                                          ShadowChoice{ShadowMethod::Rhrc, "rhrc", "R-HRC"},
                                          ShadowChoice{ShadowMethod::Local, "local", "Local rays"}};
constexpr const ShadowChoice* shadowChoice(ShadowMethod method) {
    for (const auto& choice : shadowMethods) {
        if (choice.method == method) {
            return &choice;
        }
    }
    return nullptr;
}
/// Select a concrete method before allocating passes. Diagnostic views require the reference transfer.
constexpr ShadowMethod selectShadows(ShadowMethod request, bool localSupported, bool diagnostics) {
    switch (request) {
    case ShadowMethod::Automatic:
    case ShadowMethod::Local:
        if (localSupported && !diagnostics) {
            return ShadowMethod::Local;
        }
        break;
    case ShadowMethod::Rhrc:
        break;
    }
    return ShadowMethod::Rhrc;
}

enum class GpuFormat { Rgba16F, Rg16F, R16F, R8, Buffer };
/// @return Bytes per texel (0 for buffers).
int formatBytes(GpuFormat f);

struct GpuResource {
    std::string name;
    GpuFormat format = GpuFormat::Rgba16F;
    GridSize size;                     ///< Textures.
    std::uint64_t bytes = 0;           ///< Textures: size times texel; buffers: as planned.
    bool history = false;              ///< Kept from frame to frame (never aliased).
    bool borrowed = false;             ///< Belongs to the caller (masks): never created or freed by Aether.
    int firstPass = -1, lastPass = -1; ///< Within the frame.
    int aliasOf = -1;                  ///< Shares the memory of that resource.
};

enum class GpuPassKind { Compute, Graphics };
struct GpuPass {
    std::string name;
    std::string shader; ///< File in aether/shaders (vertex and fragment: "a.vert + a.frag").
    GpuPassKind kind = GpuPassKind::Compute;
    std::array<int, 3> groups{1, 1, 1}; ///< Compute: workgroups to dispatch.
    int repeat = 1;                     ///< Dispatches of the same shader with a changing level (R-HRC).
    std::vector<int> reads, writes;     ///< Indices into GpuPlan::resources.
};

struct GpuPlan {
    std::vector<GpuResource> resources;
    std::vector<GpuPass> passes;
    std::uint64_t bytes = 0; ///< After aliasing, borrowed resources excluded.
    std::uint64_t bytesWithoutAliasing = 0;
};

/// Workgroup size of every 2D compute shader, and of the 1D ones (records, particles).
inline constexpr int groupSide = 8;
inline constexpr int groupLength = 64;
/// Most birth batches in one step, and most emitters with GPU particles: the sizes of their buffers.
inline constexpr int maxBirthBatches = 4096;
inline constexpr int maxGpuEmitters = 1024;

/// @brief The passes and resources of a frame planned by `planTargets`.
/// @param gpuParticles Capacity of the GPU particle buffer; 0: all particles stay on the CPU.
/// Local lighting traces a small number of disc lights directly, with no hierarchy buffers.
/// @param directOverlay Draw into a borrowed HDR colour target without producing bloom.
GpuPlan planGpu(const TargetPlan& plan, int gpuParticles, ShadowMethod method = ShadowMethod::Rhrc,
                bool directOverlay = false);

/// @brief Whether an emitter's particles have only visual consequences and may be simulated on the GPU:
/// drawn as sprites, no events or lights depend on them, no sticking, world space.
bool gpuEligible(const EffectDefinition& effect, int emitter);

/// @brief One run of births the CPU planned for the GPU, in std430 layout (`particleStep.comp`): the
/// births of one emitter of one instance in one fixed step, ordinals `firstOrdinal` to `firstOrdinal +
/// count - 1`, every planned birth counted whether thinning keeps it or not (as on the CPU).
struct GpuBirthBatch {
    std::uint32_t seed = 0;    ///< Instance seed.
    std::uint32_t emitter = 0; ///< Emitter index (the random stream's id).
    std::uint32_t firstOrdinal = 0;
    std::uint32_t count = 0;
    std::uint32_t params = 0;    ///< Index into the parameter buffer (GpuEmitterParams).
    std::uint32_t keepBits = 0;  ///< Keep share in 24-bit fixed point: kept when Draw::Keep's bits >> 8 < it.
    std::uint32_t essential = 0; ///< 1: priority 0, never thinned.
    std::uint32_t reserved = 0;
    float spreadSeconds = 0; ///< Births spread over this much of the step, as on the CPU.
    float rotationRad = 0;   ///< The instance's transform.
    float scale = 1;
    float originX = 0, originY = 0;
    float velocityX = 0, velocityY = 0; ///< Times inheritVelocity, already.
    float reserved2 = 0;
};
static_assert(sizeof(GpuBirthBatch) == 64);

/// @brief An emitter's particle rules with its parameters already resolved for one instance (std430).
struct GpuEmitterParams {
    std::uint32_t shape = 0; ///< EmitterShapeKind.
    std::uint32_t edgeOnly = 0;
    std::uint32_t collision = 0; ///< Collision (Stick is never on the GPU).
    std::uint32_t reserved = 0;
    float offsetX = 0, offsetY = 0, toX = 0, toY = 0;
    float halfSizeX = 0, halfSizeY = 0, radius = 0, directionRad = 0;
    float spreadRad = 0, drag = 0, followMedium = 0, restitution = 0;
    float accelerationX = 0, accelerationY = 0, friction = 0, probeM = .05f;
    float lifetimeLow = 1, lifetimeHigh = 1, speedLow = 0, speedHigh = 0;
    float sizeLow = .1f, sizeHigh = .1f, rotationLow = 0, rotationHigh = 0;
    float spinLow = 0, spinHigh = 0, reserved2 = 0, reserved3 = 0;
};
static_assert(sizeof(GpuEmitterParams) == 128);
} // namespace prkos::aether
