#include "surfaceLinePass.hpp"
#include "prkos/sokrat/grass.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace prkos::paint {
namespace {
constexpr std::size_t firstSlots = 32;
constexpr std::size_t slotBytes = LineSpan::most * sizeof(SurfacePoint);
static_assert(sizeof(SurfacePoint) == 32); // as surfaceLine.vert reads it

Pipeline linePipeline(SDL_GPUDevice* device, SDL_GPUShader* vertex, SDL_GPUShader* fragment,
                      SDL_GPUTextureFormat depth, bool through) {
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    const auto target = paintTarget(false);
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = depth;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.compare_op =
        through ? SDL_GPU_COMPAREOP_ALWAYS : SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    Pipeline result{SDL_CreateGPUGraphicsPipeline(device, &info), {device}};
    requireGpu(bool(result), "Create surface line pipeline");
    return result;
}
} // namespace

SurfaceLinePass::SurfaceLinePass(SDL_GPUDevice* device, std::filesystem::path shaders,
                                 SDL_GPUTextureFormat depth)
    : device_(device), shaders_(std::move(shaders)), depth_(depth) {}

void SurfaceLinePass::choose(std::span<const LineSpan> spans, const Bounds& view, LineWork& stats) {
    ++frame_;
    shown_.clear();
    stats.spans = spans.size();
    for (const auto& span : spans) {
        if (span.points.size() > 1 && span.points.size() <= LineSpan::most &&
            span.points.front().alongM < span.untilM &&
            sokrat::GrassVisibility{}.visible(span.drawn, view, 1, 0)) {
            shown_.push_back({&span});
        }
    }
    stats.shown = shown_.size();
    stats.heldBytes = slots_.size() * slotBytes;
}

void SurfaceLinePass::prepare() {
    if (tested_) {
        return;
    }
    const auto vertex =
        loadShader(device_, shaders_ / "surfaceLine.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1, 1);
    const auto fragment =
        loadShader(device_, shaders_ / "surfaceLine.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    tested_ = linePipeline(device_, vertex.get(), fragment.get(), depth_, false);
    through_ = linePipeline(device_, vertex.get(), fragment.get(), depth_, true);
}

void SurfaceLinePass::grow(std::size_t slots) {
    points_ = meshBuffer(device_, slots * slotBytes, SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ);
    slots_.assign(slots, {}); // everything is sent again
}

void SurfaceLinePass::upload(SDL_GPUCommandBuffer* cmd, LineWork& stats) {
    prepare();
    if (shown_.size() > slots_.size()) {
        grow(std::max(firstSlots, std::max(shown_.size(), 2 * slots_.size())));
    }
    for (const auto& shown : shown_) { // what is here stays where it is
        for (auto& slot : slots_) {
            if (slot.used && slot.id == shown.span->id) {
                slot.frame = frame_;
            }
        }
    }
    std::size_t stale = 0;
    for (auto& shown : shown_) {
        auto found = std::ranges::find_if(
            slots_, [&](const Slot& slot) { return slot.used && slot.id == shown.span->id; });
        if (found == slots_.end()) { // the one that was not wanted for longest
            found = std::ranges::min_element(
                slots_, {}, [&](const Slot& slot) { return slot.used ? 1 + std::uint64_t(slot.frame) : 0; });
            *found = {shown.span->id, shown.span->revision + 1, frame_, true};
        }
        shown.slot = std::uint32_t(found - slots_.begin());
        shown.stale = found->revision != shown.span->revision;
        found->revision = shown.span->revision;
        found->frame = frame_;
        stale += shown.stale;
    }
    stats.heldBytes = slots_.size() * slotBytes;
    if (stale == 0) {
        return;
    }
    const auto bytes = std::uint32_t(stale * slotBytes);
    if (bytes > stagingBytes_) {
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = bytes;
        staging_ = {SDL_CreateGPUTransferBuffer(device_, &info), {device_}};
        requireGpu(bool(staging_), "Create surface line upload");
        stagingBytes_ = bytes;
    }
    auto* to = static_cast<std::byte*>(SDL_MapGPUTransferBuffer(device_, staging_.get(), true));
    requireGpu(to != nullptr, "Map surface line upload");
    std::size_t at = 0;
    for (const auto& shown : shown_) {
        if (shown.stale) {
            std::memcpy(to + at, shown.span->points.data(), shown.span->points.size_bytes());
            at += shown.span->points.size_bytes();
        }
    }
    SDL_UnmapGPUTransferBuffer(device_, staging_.get());
    auto* copy = SDL_BeginGPUCopyPass(cmd);
    at = 0;
    for (const auto& shown : shown_) {
        if (shown.stale) {
            const auto size = std::uint32_t(shown.span->points.size_bytes());
            const SDL_GPUTransferBufferLocation from{staging_.get(), std::uint32_t(at)};
            const SDL_GPUBufferRegion region{points_.get(), std::uint32_t(shown.slot * slotBytes), size};
            SDL_UploadToGPUBuffer(copy, &from, &region, false);
            at += size;
        }
    }
    SDL_EndGPUCopyPass(copy);
    stats.sentBytes += at;
}

void SurfaceLinePass::draw(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const Frame& frame,
                           LineWork& stats) const {
    for (const bool through : {false, true}) {
        bool bound = false;
        for (const auto& shown : shown_) {
            const auto& span = *shown.span;
            if (span.through != through) {
                continue;
            }
            if (!bound) {
                SDL_BindGPUGraphicsPipeline(pass, through ? through_.get() : tested_.get());
                auto* points = points_.get();
                SDL_BindGPUVertexStorageBuffers(pass, 0, &points, 1);
                bound = true;
            }
            // As surfaceLine.vert has it.
            const std::array<float, 24> placed{frame.camera[0],
                                               frame.camera[1],
                                               frame.camera[2],
                                               frame.camera[3],
                                               frame.depths[0],
                                               frame.depths[1],
                                               frame.depths[2],
                                               frame.depths[3],
                                               frame.rise,
                                               frame.lowerM,
                                               frame.pixelM,
                                               span.radiusM,
                                               float(span.place[0]),
                                               float(span.place[1]),
                                               float(span.place[2]),
                                               span.untilM,
                                               float(std::cos(span.place[3])),
                                               float(std::sin(span.place[3])),
                                               0,
                                               0};
            SDL_PushGPUVertexUniformData(cmd, 0, placed.data(), 20 * sizeof(float));
            const std::array<float, 8> look{span.colour[0],
                                            span.colour[1],
                                            span.colour[2],
                                            span.colour[3],
                                            frame.pixelM,
                                            span.dashM,
                                            0,
                                            0};
            SDL_PushGPUFragmentUniformData(cmd, 0, look.data(), sizeof(look));
            const auto segments = std::uint32_t(span.points.size() - 1);
            // The first vertex says which points: six to a segment, from the slot's first point on.
            SDL_DrawGPUPrimitives(pass, 6 * segments, 1, std::uint32_t(6 * LineSpan::most * shown.slot), 0);
            ++stats.draws;
            stats.segments += segments;
        }
    }
}
} // namespace prkos::paint
