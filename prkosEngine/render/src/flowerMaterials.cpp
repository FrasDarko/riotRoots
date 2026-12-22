#include "prkos/render/flowerMaterials.hpp"
namespace prkos::paint {
namespace {
void require(bool ok) {
    if (!ok) {
        throw std::runtime_error(SDL_GetError());
    }
}

} // namespace
bool sameMesh(const build::Recipe& a, const build::Recipe& b) {
    return a.geometry == b.geometry && a.material == b.material && a.length == b.length &&
           a.radius == b.radius && a.bend == b.bend && a.twist == b.twist && a.crease == b.crease &&
           a.widths == b.widths && a.order == b.order && a.ruffle == b.ruffle && a.lobes == b.lobes &&
           a.anatomy.type == b.anatomy.type && a.anatomy.fold == b.anatomy.fold &&
           a.stack.empty() == b.stack.empty() && a.layers.opacity == b.layers.opacity && a.depth == b.depth &&
           a.spline == b.spline;
}

FlowerMaterials::FlowerMaterials(SDL_GPUDevice* gpu, SDL_Renderer* screen,
                                 const std::filesystem::path& folder)
    : device(gpu), renderer(screen), assets(folder),
      maps(
          materials, tone, [this](const auto& data) { return painter->uploadMaps(data).id; },
          [this](std::uint32_t id) { painter->releaseModel({id}); }) {}
void FlowerMaterials::bindMaps(prkos::paint::ModelInstance& instance, const build::Recipe& key, double pixels,
                               double sharedPixels) {
    auto binding = maps.request(key, pixels, wait, sharedPixels);
    instance.maps = {binding.maps};
    instance.mapDetail = binding.mapDetail;
    instance.transmission = binding.transmission;
    for (int i = 0; i < 3; ++i) {
        instance.tint[i] *= binding.tint[i];
    }
}
void FlowerMaterials::ensureAssets() {
    if (!materials.empty()) {
        return;
    }
    auto loaded = build::loadMaterials(assets / "materials/surfaces.json");
    using Image = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
    Image src(SDL_LoadPNG((assets / "materials/ceramic/tone.png").string().c_str()), SDL_DestroySurface);
    require(bool(src));
    Image rgba(SDL_ConvertSurface(src.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
    require(bool(rgba));
    tone.width = unsigned(rgba->w);
    tone.height = unsigned(rgba->h);
    tone.pixels.resize(size_t(tone.width) * tone.height);
    for (unsigned y = 0; y < tone.height; ++y) {
        auto* row = static_cast<const Uint8*>(rgba->pixels) + size_t(y) * rgba->pitch;
        for (unsigned x = 0; x < tone.width; ++x) {
            tone.pixels[size_t(y) * tone.width + x] = row[4 * x];
        }
    }
    if (device) {
        painter = std::make_unique<prkos::paint::PainterlyRenderer>(device, renderer, assets);
    }
    materials = std::move(loaded);
}

} // namespace prkos::paint