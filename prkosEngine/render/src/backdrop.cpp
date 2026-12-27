#include "prkos/render/backdrop.hpp"

#include "gpuResources.hpp"

#include <algorithm>
#include <chrono>
#include <future>

namespace prkos::render {
namespace {
using paint::requireGpu;
struct Loaded {
    backdrops::Recipe recipe;
    paint::Texture texture;
    std::size_t bytes = 0;
};
struct Painting {
    backdrops::Recipe recipe;
    std::future<backdrops::Picture> picture;
};
using State = std::unique_ptr<SDL_GPURenderState, decltype(&SDL_DestroyGPURenderState)>;
using Canvas = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
} // namespace

struct BackdropRenderer::Impl {
    SDL_GPUDevice* device;
    SDL_Renderer* compositor;
    paint::Shader shader;
    std::array<paint::Sampler, 4> samplers; ///< By repeatsAcross + 2 * repeatsDown.
    paint::Texture blank;                   ///< Of layers without a picture.
    Canvas white{nullptr, SDL_DestroyTexture};
    std::vector<Loaded> loaded;
    std::vector<Painting> painting;
    std::optional<aether::BackdropDefinition> shown, next;
    State state{nullptr, SDL_DestroyGPURenderState};

    Impl(SDL_GPUDevice* gpu, SDL_Renderer* renderer, const std::filesystem::path& shaders)
        : device(gpu), compositor(renderer),
          shader(paint::loadShader(device, shaders / "aether" / "backdrop.frag.spv",
                                   SDL_GPU_SHADERSTAGE_FRAGMENT, 1 + unsigned(aether::mostBackdropLayers),
                                   1)) {
        for (std::size_t i = 0; i < samplers.size(); ++i) {
            SDL_GPUSamplerCreateInfo info{};
            info.min_filter = info.mag_filter = SDL_GPU_FILTER_LINEAR;
            info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
            info.max_lod = 16;
            const auto edge = [](bool repeats) {
                return repeats ? SDL_GPU_SAMPLERADDRESSMODE_REPEAT : SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            };
            info.address_mode_u = edge(i & 1U);
            info.address_mode_v = edge(i & 2U);
            samplers[i] = {SDL_CreateGPUSampler(device, &info), {device}};
            requireGpu(bool(samplers[i]), "Create backdrop sampler");
        }
        std::size_t bytes = 0;
        blank = paint::uploadTexture(device, {0, 0, 0, 0}, 1, 1, false, bytes, false);
        white.reset(SDL_CreateTexture(compositor, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, 1, 1));
        constexpr std::array<Uint8, 4> texel{255, 255, 255, 255};
        requireGpu(white && SDL_UpdateTexture(white.get(), nullptr, texel.data(), 4) &&
                       SDL_SetTextureBlendMode(white.get(), SDL_BLENDMODE_NONE),
                   "Create the backdrop's canvas");
    }

    const Loaded* find(const backdrops::Recipe& recipe) const {
        const auto found = std::ranges::find(loaded, recipe, &Loaded::recipe);
        return found == loaded.end() ? nullptr : &*found;
    }
    /// Take in the pictures that are painted; when none is missing any more the next backdrop is the shown
    /// one.
    void takeOver(bool wait) {
        if (!next) {
            return;
        }
        std::erase_if(painting, [&](Painting& work) {
            if (!wait && work.picture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
                return false;
            }
            const backdrops::Picture picture = work.picture.get();
            Loaded& entry = loaded.emplace_back(Loaded{work.recipe, {}, 0});
            entry.texture = paint::uploadTexture(device, picture.rgba, Uint32(picture.width),
                                                 Uint32(picture.height), false, entry.bytes);
            return true;
        });
        const auto ready = [&](const aether::BackdropLayer& layer) {
            return layer.sun || find(layer.picture);
        };
        if (!std::ranges::all_of(next->layers, ready)) {
            return;
        }
        shown = std::move(next);
        next.reset();
        std::array<SDL_GPUTextureSamplerBinding, aether::mostBackdropLayers> bindings{};
        bindings.fill({blank.get(), samplers[0].get()});
        for (std::size_t i = 0; i < shown->layers.size(); ++i) {
            const aether::BackdropLayer& layer = shown->layers[i];
            if (!layer.sun) {
                const std::size_t edges =
                    (aether::repeatsAcross(layer) ? 1U : 0U) + (aether::repeatsDown(layer) ? 2U : 0U);
                bindings[i] = {find(layer.picture)->texture.get(), samplers[edges].get()};
            }
        }
        SDL_GPURenderStateCreateInfo info{};
        info.fragment_shader = shader.get();
        info.num_sampler_bindings = int(bindings.size());
        info.sampler_bindings = bindings.data();
        // The state before it may still be named by draws the compositor has not sent yet.
        requireGpu(SDL_FlushRenderer(compositor), "Finish the earlier backdrop");
        state.reset(SDL_CreateGPURenderState(compositor, &info));
        requireGpu(bool(state), "Create the backdrop's render state");
        std::erase_if(loaded, [&](const Loaded& entry) {
            return std::ranges::none_of(shown->layers, [&](const aether::BackdropLayer& layer) {
                return !layer.sun && layer.picture == entry.recipe;
            });
        });
    }
};

BackdropRenderer::BackdropRenderer(SDL_GPUDevice* device, SDL_Renderer* compositor,
                                   const std::filesystem::path& shaders)
    : impl(std::make_unique<Impl>(device, compositor, shaders)) {}
BackdropRenderer::~BackdropRenderer() = default;

void BackdropRenderer::show(aether::BackdropDefinition backdrop) {
    for (const aether::BackdropLayer& layer : backdrop.layers) {
        const auto same = [&](const Painting& work) { return work.recipe == layer.picture; };
        if (!layer.sun && !impl->find(layer.picture) && std::ranges::none_of(impl->painting, same)) {
            impl->painting.push_back(
                {layer.picture, std::async(std::launch::async, backdrops::paint, layer.picture)});
        }
    }
    impl->next = std::move(backdrop);
}

void BackdropRenderer::finish() {
    impl->takeOver(true);
}

bool BackdropRenderer::draw(const aether::BackdropView& view, int pixelHeight) {
    impl->takeOver(false);
    if (!impl->shown) {
        return false;
    }
    const aether::BackdropPass pass = aether::placeBackdrop(*impl->shown, view, pixelHeight);
    SDL_Renderer* compositor = impl->compositor;
    requireGpu(SDL_SetGPURenderStateFragmentUniforms(impl->state.get(), 0, &pass, sizeof pass) &&
                   SDL_SetGPURenderState(compositor, impl->state.get()) &&
                   SDL_RenderTexture(compositor, impl->white.get(), nullptr, nullptr) &&
                   SDL_SetGPURenderState(compositor, nullptr),
               "Draw the backdrop");
    return true;
}

std::size_t BackdropRenderer::textureBytes() const {
    std::size_t bytes = 0;
    for (const Loaded& entry : impl->loaded) {
        bytes += entry.bytes;
    }
    return bytes;
}
} // namespace prkos::render
