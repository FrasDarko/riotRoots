#include "app/gpuPreview.hpp"

#include "prkos/render/aetherGpu.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <mutex>
#include <utility>

namespace michelsonMorley {
namespace aether = prkos::aether;

struct GpuPreview::State {
    view::PictureCache pictures;
    std::filesystem::path shaders;
    std::mutex lock;             ///< Held for a whole frame.
    mutable std::mutex infoLock; ///< Guards `why`, `deviceName` and `isReady` (the UI reads them).
    bool tried = false;
    bool isReady = false;
    SDL_GPUDevice* device = nullptr;
    std::unique_ptr<prkos::render::AetherGpu> gpu;
    std::string why = "not started (made on the first frame drawn on the GPU)";
    std::string deviceName;

    State(const view::PictureCache& cache, std::filesystem::path folder)
        : pictures(cache), shaders(std::move(folder)) {}
    ~State() {
        gpu.reset();
        if (device) {
            SDL_DestroyGPUDevice(device);
        }
    }

    /// Make the device and the pipelines once; the lock is held.
    bool start() {
        if (tried) {
            return gpu && gpu->ready();
        }
        tried = true;
        std::string error;
        device = prkos::render::createAetherDevice(true, &error);
        if (device) {
            gpu = std::make_unique<prkos::render::AetherGpu>(device, shaders);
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
        options.localLights = job.localLights;
        options.pictures = atlases();
        prkos::render::AetherGpuFrame frame =
            gpu->render(job.plan, job.products, job.obstacles, &job.system.medium(), job.settings, options);
        if (!frame.ok) {
            result.error = frame.error;
            return result;
        }
        result.reference = std::move(frame.reference);
        result.notes = std::move(frame.notes);
        GpuTimes& t = result.times;
        t.device = deviceName;
        t.frameMs = frame.frameMs;
        t.uploadMs = frame.uploadMs;
        t.readBackMs = frame.readBackMs;
        t.residentBytes = frame.residentBytes;
        t.lightingReused = frame.lightingReused;
        t.localLights = frame.localLights;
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

GpuPreview::GpuPreview(const view::PictureCache& pictures, std::filesystem::path shaderFolder)
    : state(std::make_shared<State>(pictures, std::move(shaderFolder))) {}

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
