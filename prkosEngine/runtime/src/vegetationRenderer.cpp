#include "prkos/render/flowerModel.hpp"
#include "prkos/runtime/vegetationScene.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace prkos::paint {
struct VegetationRenderer::Impl {
    FieldRenderer field;
    SDL_GPUDevice* device;
    SDL_Renderer* renderer;
    std::filesystem::path folder;
    std::unique_ptr<GrassRenderer> patches;
    FlowerMaterials materials;
    struct Close {
        veg::Motion motion;
        veg::Plane plane{};
        bool seen = false;
    };
    std::map<std::uint32_t, Close> moving;
    std::vector<std::unique_ptr<FlowerModel>> models;
    std::vector<std::uint32_t> indices;
    FlowerBatch batch;

    Impl(SDL_GPUDevice* gpu, SDL_Renderer* screen, const std::filesystem::path& assets)
        : field(gpu, screen, assets), device(gpu), renderer(screen), folder(assets),
          materials(gpu, screen, assets) {}

    void collect(const VegetationScene& scene, const veg::Visible& visible, veg::Plane plane) {
        const auto& view = scene.view;
        const auto ground = size_t(plane);
        indices.clear();
        batch.scene.clear();
        batch.palettes.clear();
        if (!view.flowers || view.coverage[ground] || view.flowerDetail == veg::FlowerDetail::Reduced ||
            scene.assemblies.empty()) {
            std::erase_if(moving, [plane](const auto& entry) { return entry.second.plane == plane; });
            return;
        }
        for (auto& [index, state] : moving) {
            state.seen = state.plane != plane;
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
                    state.plane = plane;
                    state.seen = true;
                    indices.push_back(i);
                    auto frame = view.frame;
                    frame.growth = veg::growthAt(root, frame.growth);
                    state.motion.advance(source.rig, frame, view.scale * root.height);
                    // Preserve the field shader's wind and contact angle across the projection change.
                    auto pose =
                        veg::animate(form, {frame.growth, frame.seconds, 0,
                                            veg::bendAt(root, plane, view, std::max(form.left, form.right))});
                    const size_t first = batch.scene.size();
                    models[j]->append(batch, source.recipe, source.rig, state.motion, pose,
                                      {view.width,
                                       view.height,
                                       view.scale * root.height,
                                       centre * (1. / root.height),
                                       {root.x, root.y},
                                       root.height});
                    if (view.meadow) {
                        const float warmth = 2 * root.phase - 1;
                        for (size_t part = first; part < batch.scene.size(); ++part) {
                            auto& tint = batch.scene[part].tint;
                            tint[0] *= 1 + .26f * warmth;
                            tint[2] *= 1 - .28f * warmth;
                        }
                    }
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
void VegetationRenderer::upload(const VegetationScene& scene, bool stream) {
    impl->moving.clear();
    impl->models.clear();
    impl->models.resize(scene.assemblies.size());
    if (!scene.patchesOnly) {
        impl->field.upload(scene.library, scene.field);
    }
    if (!scene.patches.empty()) {
        if (!impl->patches) {
            impl->patches = std::make_unique<GrassRenderer>(impl->device, impl->renderer, impl->folder);
        }
        impl->patches->upload(scene.patches, stream);
    } else {
        impl->patches.reset();
    }
}
const GrassStats& VegetationRenderer::grassStats() const {
    static const GrassStats empty;
    return impl->patches ? impl->patches->stats() : empty;
}
void VegetationRenderer::restoreGrass(const VegetationScene& scene) {
    impl->patches->cancelStage();
    for (size_t i = 0; i < scene.patches.size(); ++i)
        impl->patches->update(i, scene.patches[i], true, false);
}
void VegetationRenderer::cancelGrassUpdate() {
    impl->patches->cancelStage();
}
bool VegetationRenderer::updateGrass(size_t index, const GrassObject& patch) {
    return impl->patches->stage(index, patch);
}
size_t VegetationRenderer::closeCount() const {
    return impl->moving.size();
}
bool VegetationRenderer::pending() const {
    return closeCount() && impl->materials.pending();
}
SDL_Texture* VegetationRenderer::draw(VegetationScene& scene, const Camera& camera, const Viewport& viewport,
                                      veg::Plane plane) {
    auto* layer = drawField(scene, camera, viewport, plane);
    return impl->patches ? impl->patches->draw(scene.patches, scene.grass, plane != veg::Plane::Back, layer)
                         : layer;
}
GrassPass VegetationRenderer::grassPass(VegetationScene& scene) {
    impl->patches->prepare(scene.patches, scene.grass);
    return {impl->patches.get(), scene.patches, &scene.grass};
}
SDL_Texture* VegetationRenderer::drawField(VegetationScene& scene, const Camera& camera,
                                           const Viewport& viewport, veg::Plane plane) {
    auto& p = *impl;
    if (scene.patchesOnly) {
        return nullptr;
    }
    auto visible = veg::select(scene.field, scene.view);
    for (size_t i = 0; i < visible.patches.size(); ++i) {
        if (i != size_t(plane)) {
            visible.patches[i].clear();
        }
    }
    p.materials.beginMaps();
    p.collect(scene, visible, plane);
    auto* texture = p.field.drawSelected(scene.field, scene.view, visible, p.indices, plane);
    if (!p.batch.scene.empty()) {
        // Keep both passes in the GPU queue. SDL may defer a render-target copy until present.
        p.materials.models().drawModels(
            p.batch.scene, camera, viewport,
            {.towardsSun = {-.42f, -.5f, .76f}, .ambient = .46f, .sun = .8f, .rise = 0}, false, texture);
    }
    return texture;
}
} // namespace prkos::paint
