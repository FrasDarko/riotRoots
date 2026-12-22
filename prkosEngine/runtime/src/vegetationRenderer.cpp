#include "prkos/render/flowerModel.hpp"
#include "prkos/runtime/vegetationScene.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace prkos::paint {
struct VegetationRenderer::Impl {
    FieldRenderer field;
    SDL_Renderer* renderer;
    FlowerMaterials materials;
    struct Close {
        veg::Motion motion;
        bool seen = false;
    };
    std::map<std::uint32_t, Close> moving;
    std::vector<std::unique_ptr<FlowerModel>> models;
    std::vector<std::uint32_t> indices;
    FlowerBatch batch;

    Impl(SDL_GPUDevice* gpu, SDL_Renderer* screen, const std::filesystem::path& assets)
        : field(gpu, screen, assets), renderer(screen), materials(gpu, screen, assets) {}

    void collect(const VegetationScene& scene, const veg::Visible& visible) {
        const auto& view = scene.view;
        constexpr auto plane = veg::Plane::Ground;
        constexpr auto ground = size_t(plane);
        indices.clear();
        batch.scene.clear();
        batch.palettes.clear();
        if (!view.flowers || view.coverage[ground] || view.flowerDetail == veg::FlowerDetail::Reduced ||
            scene.assemblies.empty()) {
            moving.clear();
            return;
        }
        for (auto& [index, state] : moving) {
            state.seen = false;
        }
        const double scale = view.scale * (view.economical ? .65 : 1.);
        const auto halfWidth = view.width * .5 / view.scale, halfHeight = view.height * .5 / view.scale;
        for (size_t j = 0; j < scene.assemblies.size(); ++j) {
            const auto& source = scene.assemblies[j];
            const auto& form = source.rig.form;
            // Each planted instance is shorter than its prototype. Skip entire species at a distance.
            if (form.arc.back() * scale < 112) {
                continue;
            }
            bool started = false;
            for (const auto* patch : visible.patches[ground]) {
                const auto range = patch->flowers[j];
                for (std::uint32_t i = range.first; i < range.first + range.count; ++i) {
                    const auto& root = scene.field.roots[i];
                    const double radius = scene.library.flowers[j].radius * root.height;
                    auto centre = view.centre - veg::Vec2{root.x, root.y};
                    if (std::abs(centre.x) > halfWidth + radius || std::abs(centre.y) > halfHeight + radius ||
                        form.arc.back() * scale * root.height < (moving.contains(i) ? 112 : 128)) {
                        continue;
                    }
                    if (!started) {
                        materials.ensureAssets();
                        if (!models[j]) {
                            auto model = std::make_unique<FlowerModel>(materials);
                            model->prepare(source.recipe, source.rig);
                            models[j] = std::move(model);
                        }
                        models[j]->begin(scale);
                        started = true;
                    }
                    auto& state = moving[i];
                    state.seen = true;
                    indices.push_back(i);
                    auto frame = view.frame;
                    frame.growth = veg::growthAt(root, frame.growth);
                    state.motion.advance(source.rig, frame, view.scale * root.height);
                    // Preserve the field shader's wind and contact angle across the projection change.
                    auto pose =
                        veg::animate(form, {frame.growth, frame.seconds, 0,
                                            veg::bendAt(root, plane, view, std::max(form.left, form.right))});
                    models[j]->append(batch, source.recipe, source.rig, state.motion, pose,
                                      {view.width,
                                       view.height,
                                       view.scale * root.height,
                                       centre * (1. / root.height),
                                       {root.x, root.y},
                                       root.height});
                }
            }
            if (started) {
                models[j]->finish();
            }
        }
        std::erase_if(moving, [](const auto& entry) { return !entry.second.seen; });
        std::ranges::sort(indices);
    }
};
VegetationRenderer::VegetationRenderer(SDL_GPUDevice* gpu, SDL_Renderer* renderer,
                                       const std::filesystem::path& assets)
    : impl(std::make_unique<Impl>(gpu, renderer, assets)) {}
VegetationRenderer::~VegetationRenderer() = default;
void VegetationRenderer::upload(const VegetationScene& scene) {
    impl->moving.clear();
    impl->models.clear();
    impl->models.resize(scene.assemblies.size());
    impl->field.upload(scene.library, scene.field);
}
size_t VegetationRenderer::closeCount() const {
    return impl->moving.size();
}
bool VegetationRenderer::pending() const {
    return closeCount() && impl->materials.pending();
}
SDL_Texture* VegetationRenderer::draw(VegetationScene& scene, const Camera& camera,
                                      const Viewport& viewport) {
    auto& p = *impl;
    const auto visible = veg::select(scene.field, scene.view);
    p.materials.beginMaps();
    p.collect(scene, visible);
    auto* texture = p.field.drawSelected(scene.field, scene.view, visible, p.indices);
    if (p.batch.scene.empty()) {
        return texture;
    }
    auto* previous = SDL_GetRenderTarget(p.renderer);
    if (!SDL_SetRenderTarget(p.renderer, texture)) {
        throw std::runtime_error(SDL_GetError());
    }
    try {
        p.materials.models().drawModels(
            p.batch.scene, camera, viewport,
            {.towardsSun = {-.42f, -.5f, .76f}, .ambient = .46f, .sun = .8f, .rise = 0});
    } catch (...) {
        SDL_SetRenderTarget(p.renderer, previous);
        throw;
    }
    if (!SDL_SetRenderTarget(p.renderer, previous)) {
        throw std::runtime_error(SDL_GetError());
    }
    return texture;
}
} // namespace prkos::paint