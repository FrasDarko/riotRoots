/// @file
/// @brief Internal SDL GPU ownership and registered image uploads on one device.
#pragma once
#include "riot/render/painterlyRenderer.hpp"
#include "riot/procgen/legacyTerrain/rockSegmentation.hpp"
#include <SDL3/SDL.h>
namespace riot::paint {
/// @brief Releases an object through its creating device after SDL retires pending uses.
template <auto release> struct GpuDelete {
    SDL_GPUDevice* device{};
    template <class Object> void operator()(Object* object) const {
        release(device, object);
    }
};
template <class Object, auto release> using GpuOwner = std::unique_ptr<Object, GpuDelete<release>>;
using Texture = GpuOwner<SDL_GPUTexture, SDL_ReleaseGPUTexture>;
using Buffer = GpuOwner<SDL_GPUBuffer, SDL_ReleaseGPUBuffer>;
using Shader = GpuOwner<SDL_GPUShader, SDL_ReleaseGPUShader>;
using Pipeline = GpuOwner<SDL_GPUGraphicsPipeline, SDL_ReleaseGPUGraphicsPipeline>;
using Sampler = GpuOwner<SDL_GPUSampler, SDL_ReleaseGPUSampler>;
/// @brief Throw an English operation diagnostic with the last SDL error on failure.
void requireGpu(bool ok, const char* operation);
/// @brief Load a build-compiled SPIR-V shader. The caller owns the returned module.
Shader loadShader(SDL_GPUDevice* device, const std::filesystem::path& path, SDL_GPUShaderStage stage,
                  unsigned samples, unsigned uniforms);
/// @brief Device-local static triangles uploaded via a temporary transfer buffer.
Buffer uploadMesh(SDL_GPUDevice* device, std::span<const Vertex> vertices);
/// @brief Upload a static linear RGBA8 geological field and its mip chain. Adds allocated bytes to total.
Texture uploadRockMap(SDL_GPUDevice* device, const legacyTerrain::RockMap& map, size_t& total);
/// @brief Device textures share one registration and sampler. Opaque geology packs roughness with pigment.
struct SurfaceMaps {
    Texture albedo, relief, response;
    Sampler sampler;
    size_t bytes{};
    bool constantHeight{}; ///< Without a registered height map all height differences are exactly zero.
};
/// @brief Row-major top-to-bottom RGBA8 maps with matching registered dimensions.
/// @details Pigment is sRGB. Relief packs normal XYZ and height. Response packs roughness and metal. Compact
/// opaque geology uses linear pigment alpha for roughness and leaves response empty.
struct PackedMaps {
    std::vector<Uint8> color, detail, response;
};
/// @brief Decode and validate immutable PNGs and pack their channels identically for native consumers.
PackedMaps packMaps(const std::filesystem::path& folder, const Registration& definition,
                    bool compactConstants = false);
/// @brief Opaque neutral steel for an unavailable industrial master, independent of the filesystem.
SurfaceMaps neutralMaps(SDL_GPUDevice* device);
/// @brief Decode original maps, pack linear data channels, upload once and build mip chains on the GPU.
SurfaceMaps loadMaps(SDL_GPUDevice* device, const std::filesystem::path& folder,
                     const Registration& definition, RenderStats& stats);
} // namespace riot::paint
