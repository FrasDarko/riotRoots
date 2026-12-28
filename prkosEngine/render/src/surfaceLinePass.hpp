/// @file
/// @brief Internal: keeps the spans of lines on the GPU and draws those in view
/// (prkos/render/surfaceLines.hpp).
/// @code
///   lines.choose(level.lines, view);                  // what is in the view
///   if (lines.any()) { lines.upload(cmd, stats); ... lines.draw(cmd, pass, frame, stats); }
/// @endcode
#pragma once
#include "gpuResources.hpp"
#include "prkos/render/surfaceLines.hpp"
#include <filesystem>
#include <vector>

namespace prkos::paint {
class SurfaceLinePass {
public:
    /// Pipelines are made with the first line, not before.
    SurfaceLinePass(SDL_GPUDevice* device, std::filesystem::path shaders, SDL_GPUTextureFormat depth);
    /// @brief Take this frame's spans; what is out of `view` is left out.
    void choose(std::span<const LineSpan> spans, const Bounds& view, LineWork& stats);
    bool any() const {
        return !shown_.empty();
    }
    /// @brief Send what changed. Outside a render pass.
    void upload(SDL_GPUCommandBuffer* cmd, LineWork& stats);
    /// @brief How the view lies, as building.vert has it.
    struct Frame {
        std::array<float, 4> camera; ///< Its centre, and the scale to the target.
        std::array<float, 4>
            depths; ///< The front's depth, units per metre, the nearest depth, one over the span.
        float rise{}, lowerM{}, pixelM{};
    };
    void draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Frame& frame, LineWork& stats) const;

private:
    struct Slot {
        std::uint64_t id{};
        std::uint32_t revision{};
        std::uint32_t frame{}; ///< When it was last wanted.
        bool used{};
    };
    struct Shown {
        const LineSpan* span{};
        std::uint32_t slot{};
        bool stale{};
    };
    void prepare();
    void grow(std::size_t slots);

    SDL_GPUDevice* device_;
    std::filesystem::path shaders_;
    SDL_GPUTextureFormat depth_;
    Pipeline tested_, through_;
    Buffer points_;
    GpuOwner<SDL_GPUTransferBuffer, SDL_ReleaseGPUTransferBuffer> staging_;
    std::uint32_t stagingBytes_{};
    std::vector<Slot> slots_;
    std::vector<Shown> shown_;
    std::uint32_t frame_{};
};
} // namespace prkos::paint
