#include "app/gpuPreview.hpp"

#include "studio/display.hpp"
#include "view/screenTexture.hpp"

#include "prkos/render/aetherGpu.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <utility>

namespace michelsonMorley {
namespace aether = prkos::aether;

namespace {
// A partial list would open holes in the shadow. Use the existing mask if any light blocker
// cannot be represented, even if it is hidden in the backdrop.
using ShadowBoxes = std::array<prkos::render::AetherShadowBox, prkos::render::maxShadowBoxes>;
std::optional<std::span<const prkos::render::AetherShadowBox>> shadowBoxes(const GpuFrameJob& job,
                                                                           ShadowBoxes& boxes) {
    std::size_t count = 0;
    for (const auto& source : job.maskSources) {
        if (!source.light) {
            continue;
        }
        for (const auto& part : source.parts) {
            if (source.transmission != 0 || part.kind != PartKind::Quad || part.points.size() != 4 ||
                count == boxes.size()) {
                return std::nullopt;
            }
            const auto& p = part.points;
            const double dx = p[1].x - p[0].x, dy = p[1].y - p[0].y;
            const double w = std::hypot(dx, dy), h = std::hypot(p[3].x - p[0].x, p[3].y - p[0].y);
            if (!(w > 0 && h > 0)) {
                return std::nullopt;
            }
            boxes[count++] = {
                {(p[0].x + p[2].x) / 2, (p[0].y + p[2].y) / 2}, {w / 2, h / 2}, {dx / w, dy / w}};
        }
    }
    if (!count && !job.obstacles.light.empty()) {
        return std::nullopt;
    }
    return std::span(boxes).first(count);
}

ContentHash backdropKey(const GpuFrameJob& job) {
    const auto& map = job.plan.composite.map;
    Hasher h;
    h.add(std::uint64_t(map.size.width)).add(std::uint64_t(map.size.height));
    h.add(map.area.left).add(map.area.top).add(map.area.right).add(map.area.bottom);
    h.add(job.background.r).add(job.background.g).add(job.background.b);
    for (const auto& shape : job.silhouettes) {
        h.add(shape.colour.r).add(shape.colour.g).add(shape.colour.b).add(std::uint64_t(shape.parts.size()));
        for (const auto& part : shape.parts) {
            h.add(std::uint64_t(part.kind)).add(part.radiusM).add(std::uint64_t(part.points.size()));
            for (const auto& point : part.points) {
                h.add(point.x).add(point.y);
            }
        }
    }
    return h.value();
}
} // namespace

struct GpuPreview::State {
    view::PictureCache pictures;
    std::filesystem::path shaders;
    std::mutex lock;             ///< Held for a whole frame.
    mutable std::mutex infoLock; ///< Guards `why`, `deviceName` and `isReady` (the UI reads them).
    bool tried = false;
    bool isReady = false;
    const bool sharedDevice;
    std::shared_ptr<SDL_GPUDevice> device;
    std::array<std::shared_ptr<view::GpuPicture>, 3> slots{};
    std::shared_ptr<const aether::Grid<aether::Rgb>> backdrop;
    ContentHash backdropHash = 0;
    std::string displayFailure;
    std::unique_ptr<prkos::render::AetherGpu> gpu;
    std::string why = "not started (made on the first frame drawn on the GPU)";
    std::string deviceName;

    State(const view::PictureCache& cache, std::filesystem::path folder, SDL_GPUDevice* borrowed)
        : pictures(cache), shaders(std::move(folder)), sharedDevice(borrowed != nullptr) {
        if (borrowed) {
            device = {borrowed, [](SDL_GPUDevice*) {}};
        }
    }

    /// Make the device and the pipelines once; the lock is held.
    bool start() {
        if (tried) {
            return gpu && gpu->ready();
        }
        tried = true;
        std::string error;
        if (!device) {
            if (auto* own = prkos::render::createAetherDevice(true, &error)) {
                device = {own, SDL_DestroyGPUDevice};
            }
        }
        if (device) {
            gpu = std::make_unique<prkos::render::AetherGpu>(device.get(), shaders);
            if (!gpu->ready()) {
                error = "Aether's pipelines: " + gpu->error();
            }
        }
        const std::lock_guard<std::mutex> hold(infoLock);
        isReady = gpu && gpu->ready();
        why = isReady ? std::string() : error;
        deviceName = isReady ? gpu->deviceName() : std::string();
        return isReady;
    }

    prkos::render::AetherPictures atlases() const {
        const view::PictureCache cache = pictures;
        return [cache](const aether::EffectDefinition& effect, int texture) {
            prkos::render::AetherPicture out;
            if (texture < 0 || std::size_t(texture) >= effect.textures.size()) {
                return out;
            }
            const aether::TextureDef& def = effect.textures[std::size_t(texture)];
            const std::shared_ptr<const view::LinearPicture> image =
                cache.linear(def.path, def.colourSpace, def.alpha);
            if (!image || image->width == 0 || image->height == 0) {
                return out;
            }
            const std::shared_ptr<const view::StoredPicture> stored = cache.stored(def.path);
            out.width = image->width;
            out.height = image->height;
            out.texels = image->texels;
            out.key = Hasher()
                          .add(def.path)
                          .add(std::uint64_t(def.colourSpace))
                          .add(std::uint64_t(def.alpha))
                          .add(std::uint64_t(stored ? stored->hash : 0))
                          .value();
            out.owner = image;
            return out;
        };
    }

    // Never overwrite the worker's most recent result or a picture the UI still holds.
    std::shared_ptr<view::GpuPicture> displayTarget(aether::GridSize size) {
        for (auto& slot : slots) {
            if (slot && slot.use_count() > 1) {
                continue;
            }
            if (slot && slot->width == size.width && slot->height == size.height) {
                return slot;
            }
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            info.usage = SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_TEXTUREUSAGE_SAMPLER;
            info.width = Uint32(size.width);
            info.height = Uint32(size.height);
            info.layer_count_or_depth = info.num_levels = 1;
            auto next = std::make_shared<view::GpuPicture>();
            next->device = device;
            next->texture = SDL_CreateGPUTexture(device.get(), &info);
            if (!next->texture) {
                displayFailure = SDL_GetError();
                return {};
            }
            next->width = size.width;
            next->height = size.height;
            slot = std::move(next);
            return slot;
        }
        return {};
    }

    void prepareDisplay(const GpuFrameJob& job, prkos::render::AetherGpuDisplay& out) {
        const auto& settings = *job.display;
        const auto& map = job.plan.composite.map;
        out.exposure = std::exp2(settings.exposureEv);
        out.reinhard = settings.toneMap == ToneMap::Reinhard;
        if (settings.bloom && settings.bloomStrength > 0) {
            out.bloomStrength = settings.bloomStrength;
            out.bloomBoxRadius = bloomBoxRadius(settings.bloomRadiusM / map.cellWidth());
        }
        if (settings.standInScene) {
            out.background = job.background;
            if (!job.silhouettes.empty()) {
                const auto key = backdropKey(job);
                if (!backdrop || key != backdropHash) {
                    backdrop = std::make_shared<const aether::Grid<aether::Rgb>>(
                        standInImage(map, job.silhouettes, job.background));
                    backdropHash = key;
                }
                out.backdrop = backdrop;
            }
        }
    }

    GpuFrameResult render(const GpuFrameJob& job) {
        GpuFrameResult result;
        const std::lock_guard<std::mutex> hold(lock);
        if (!start()) {
            const std::lock_guard<std::mutex> info(infoLock);
            result.error = why;
            return result;
        }
        prkos::render::AetherGpuOptions options;
        options.timePasses = job.timePasses;
        options.readBack = true;
        options.keepViews = job.settings.keepViews;
        options.reuseLighting = job.reuseLighting;
        options.shadows =
            job.localLights ? prkos::aether::ShadowMethod::Automatic : prkos::aether::ShadowMethod::Rhrc;
        ShadowBoxes boxes;
        if (job.localLights) {
            options.shadowBoxes = shadowBoxes(job, boxes);
        }
        options.pictures = atlases();
        if (job.display && displayFailure.empty()) {
            if (auto slot = displayTarget(job.plan.composite.map.size)) {
                prepareDisplay(job, options.display);
                options.display.target = slot->texture;
                options.display.deferWait = sharedDevice; // windowless timing includes completion
                options.readBack = false;
                result.gpuPicture = std::move(slot);
            }
        }
        const auto draw = [&] {
            return gpu->render(job.plan, job.products, job.obstacles, &job.system.medium(), job.settings,
                               options);
        };
        auto frame = draw();
        if (!frame.ok && result.gpuPicture) {
            displayFailure = frame.error;
            result.gpuPicture.reset();
            options.display = {};
            options.readBack = true;
            frame = draw();
        }
        if (!frame.ok) {
            result.error = frame.error;
            return result;
        }
        result.reference = std::move(frame.reference);
        result.notes = std::move(frame.notes);
        if (job.display && !displayFailure.empty()) {
            result.notes.push_back("using CPU display conversion: " + displayFailure);
        }
        GpuTimes& t = result.times;
        t.device = deviceName;
        t.frameMs = frame.frameMs;
        t.uploadMs = frame.uploadMs;
        t.readBackMs = frame.readBackMs;
        t.residentBytes = frame.residentBytes;
        t.lightingReused = frame.lightingReused;
        t.localLights = frame.shadows == prkos::aether::ShadowMethod::Local;
        t.pixelShadows = frame.pixelShadows;
        for (const prkos::render::AetherPassTime& p : frame.passes) {
            t.passes.push_back({p.name, p.ms, p.dispatches});
        }
        if (job.timeMedium) {
            const aether::Medium& medium = job.system.medium();
            const aether::EffectSystem::MediumStepInputs last = job.system.lastMediumStep();
            // The CPU medium has half the plan's cells per axis (quality.cpp): step the plan's grid.
            const int cpuWidth = std::max(medium.density().size.width, 1);
            const int scale = std::max(1, (job.plan.density.map.size.width + cpuWidth / 2) / cpuWidth);
            const prkos::render::AetherMediumStep step =
                gpu->stepMedium(medium,
                                {.dt = job.stepSeconds,
                                 .time = last.time,
                                 .pushes = last.pushes,
                                 .sources = last.sources,
                                 .walls = &job.obstacles.collision,
                                 .scale = scale},
                                {.timePasses = job.timePasses, .readBack = false});
            if (step.ok) {
                t.mediumMs = step.ms;
                t.mediumDensity = step.densitySize;
                for (const prkos::render::AetherPassTime& p : step.passes) {
                    if (p.name == "velocity" || p.name == "density") {
                        t.mediumPasses.push_back({p.name, p.ms, p.dispatches});
                    }
                }
                for (const std::string& note : step.notes) {
                    result.notes.push_back("medium step: " + note);
                }
            } else {
                result.notes.push_back("medium step not timed: " + step.error);
            }
        }
        result.ok = true;
        return result;
    }
};

GpuPreview::GpuPreview(const view::PictureCache& pictures, std::filesystem::path shaderFolder,
                       SDL_Renderer* renderer)
    : state(std::make_shared<State>(pictures, std::move(shaderFolder),
                                    renderer ? SDL_GetGPURendererDevice(renderer) : nullptr)) {}

bool GpuPreview::canPresent() const {
    return state->sharedDevice;
}

GpuRenderer GpuPreview::renderer() const {
    std::shared_ptr<State> s = state;
    return [s](const GpuFrameJob& job) { return s->render(job); };
}

std::string GpuPreview::status() const {
    const std::lock_guard<std::mutex> hold(state->infoLock);
    return state->why.empty() ? state->deviceName : state->why;
}

bool GpuPreview::ready() const {
    const std::lock_guard<std::mutex> hold(state->infoLock);
    return state->isReady;
}
} // namespace michelsonMorley
