#include "prkos/render/atmosphere.hpp"
#include "gpuResources.hpp"
#include "prkos/aether/fogEdges.hpp"
#include "prkos/procgen/vegetation/field.hpp"
#include "prkos/render/grass.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <map>
#include <numbers>
#include <optional>
#include <tuple>

namespace prkos::render {
namespace fx = aether;
namespace {
fx::Rgb rgb(const std::array<float, 3>& c) {
    return {c[0], c[1], c[2]};
}
float decoded(std::uint8_t v, fx::ColourSpace space) {
    float x = float(v) / 255;
    return space == fx::ColourSpace::Linear ? x
           : x <= .04045f                   ? x / 12.92f
                                            : std::pow((x + .055f) / 1.055f, 2.4f);
}

// Keep immutable contour work off the render thread. Start a replacement before the viewport
// reaches the guard, without invalidating the current textures while the job is in flight.
struct FogCache {
    fx::WorldGeometry world;
    fx::GridSize window;
    WorldPoint pan{};
    fx::GridMap map;
    fx::FogEdges requested{}, active{};
    paint::Texture cover, pages;
    std::future<fx::FogMask> job;
    fx::FogEdges pending{};
    std::size_t bytes{};
    int detailed{}, tiles{};

    explicit FogCache(fx::WorldGeometry geometry) : world(geometry) {}
    void release() {
        map = {};
        requested = active = fx::FogEdges::Low;
        cover.reset();
        pages.reset();
        if (job.valid() && job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            job.get();
        }
    }

    void prepare(fx::PlaneRect view, fx::FogEdges mode) {
        if (mode == fx::FogEdges::Low || job.valid() || !window.cells() || view.empty()) {
            return;
        }
        if (requested == mode && fx::coversView(map, view, window)) {
            // Start the next job while the current mask can still cover two more frames.
            const double dx = pan.x < 0 ? view.left - map.area.left : map.area.right - view.right;
            const double dy = pan.y < 0 ? view.top - map.area.top : map.area.bottom - view.bottom;
            if (dx >= std::max(view.width() * .055, 2 * std::abs(pan.x)) &&
                dy >= std::max(view.height() * .055, 2 * std::abs(pan.y))) {
                return;
            }
        }
        pending = mode;
        job = std::async(std::launch::async, [geometry = world, grid = fx::fogEdgeMap(view, window, pan),
                                              mode] { return fx::makeFogMask(geometry, grid, mode); });
    }

    bool resolve(SDL_GPUDevice* device, fx::PlaneRect view, fx::FogEdges mode) {
        if (mode == fx::FogEdges::Low) {
            return false;
        }
        prepare(view, mode);
        // Initial load is deterministic even for a one-frame capture. During scrolling keep using
        // the cached mask. A jump outside its bounds uses ordinary front masking until ready.
        if (job.valid() && (!cover || job.wait_for(std::chrono::seconds(0)) == std::future_status::ready)) {
            auto result = job.get();
            if (pending == mode && fx::canSampleFogMask(result.map, view)) {
                std::size_t size = 0;
                const auto upload = [&](const auto& grid, SDL_GPUTextureFormat format, Uint32 stride) {
                    return paint::uploadPixels(device, grid.cells.data(), Uint32(grid.size.width),
                                               Uint32(grid.size.height), format, stride, size);
                };
                auto texture = upload(result.pixels, SDL_GPU_TEXTUREFORMAT_R8_UNORM, 1);
                paint::Texture table;
                if (!result.pages.cells.empty()) {
                    table = upload(result.pages, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4);
                }
                map = result.map;
                cover = std::move(texture);
                pages = std::move(table);
                bytes = size;
                requested = mode;
                active = result.mode;
                detailed = result.detailed;
                tiles = int(result.pages.size.cells());
            }
        }
        return cover && fx::canSampleFogMask(map, view);
    }

    void bind(paint::AtmosphereLayer& layer, fx::PlaneRect view, const fx::ObstacleShape* wall) const {
        layer.cover = cover.get();
        layer.pages = pages.get();
        layer.sdf = active == fx::FogEdges::Sdf;
        const double sx = view.width() / window.width, sy = view.height() / window.height;
        const auto offset = map.toCells({view.left, view.top});
        layer.mapping = {float(sx / map.cellWidth()), float(sy / map.cellHeight()), float(offset.x),
                         float(offset.y)};
        if (wall && wall->hidesMedium) {
            layer.opacity = std::clamp(wall->coverage, 0.f, 1.f);
            const auto c = wall->centre, h = wall->halfSize;
            layer.wall = {float((c.x - h.x - view.left) / sx), float((c.y - h.y - view.top) / sy),
                          float((c.x + h.x - view.left) / sx), float((c.y + h.y - view.top) / sy)};
        }
    }
};
} // namespace

struct Atmosphere::State {
    SDL_GPUDevice* device;
    std::filesystem::path assets;
    fx::WorldMasks masks;
    FogCache cache;
    Environment environment;
    bool cameraCut = false;
    const vegetation::Field* field{};
    const vegetation::View* view{};
    const paint::GrassPass* grass{};
    fx::ReferenceSettings settings{};
    std::vector<fx::ObstacleShape> shapes;
    std::vector<fx::LightSource> sources;
    std::vector<WorldPoint> apertures;
    fx::FrameProducts optical;
    std::future<std::unique_ptr<AetherGpu>> starting;
    std::unique_ptr<AetherGpu> gpu;
    paint::Texture output, foreground;
    fx::GridSize size{};
    std::uint64_t nextPicture{};
    struct Picture {
        std::vector<fx::Rgba> pixels;
        AetherPicture image;
    };
    std::map<std::tuple<std::string, fx::ColourSpace, fx::AlphaMode>, Picture> pictures;
    State(SDL_GPUDevice* d, const std::filesystem::path& path, fx::WorldGeometry world)
        : device(d), assets(path), masks(world), cache(world) {}
    AetherPicture picture(const fx::TextureDef& texture) {
        auto [it, added] =
            pictures.try_emplace(std::make_tuple(texture.path, texture.colourSpace, texture.alpha));
        Picture& p = it->second;
        if (!added || !texture.path.starts_with("effects/") || texture.path.find("..") != std::string::npos) {
            return p.image;
        }
        using Image = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
        Image png(SDL_LoadPNG((assets / texture.path).string().c_str()), SDL_DestroySurface);
        Image rgba(png ? SDL_ConvertSurface(png.get(), SDL_PIXELFORMAT_RGBA32) : nullptr, SDL_DestroySurface);
        if (!rgba) {
            SDL_Log("Aether image %s: %s", texture.path.c_str(), SDL_GetError());
            return {};
        }
        p.pixels.reserve(std::size_t(rgba->w) * std::size_t(rgba->h));
        for (int y = 0; y < rgba->h; ++y) {
            auto* row = static_cast<const std::uint8_t*>(rgba->pixels) + y * rgba->pitch;
            for (int x = 0; x < rgba->w; ++x) {
                const auto* c = row + 4 * x;
                const float a = float(c[3]) / 255, k = texture.alpha == fx::AlphaMode::Straight ? a : 1;
                p.pixels.push_back({decoded(c[0], texture.colourSpace) * k,
                                    decoded(c[1], texture.colourSpace) * k,
                                    decoded(c[2], texture.colourSpace) * k, a});
            }
        }
        p.image = {rgba->w, rgba->h, p.pixels, ++nextPicture};
        return p.image;
    }
};

Atmosphere::Atmosphere(SDL_GPUDevice* device, const std::filesystem::path& assets, fx::WorldGeometry world)
    : state(std::make_unique<State>(device, assets, world)) {}
Atmosphere::~Atmosphere() = default;
void Atmosphere::preloadPictures(const fx::EffectDefinition& effect) {
    for (const auto& texture : effect.textures) {
        state->picture(texture);
    }
}
void Atmosphere::reloadPictures() {
    state->pictures.clear();
}
bool Atmosphere::warming() const {
    return state->starting.valid();
}
bool Atmosphere::warm(bool wait) {
    auto& s = *state;
    if (!s.gpu) {
        if (!warming()) {
            s.starting =
                std::async(std::launch::async, [device = s.device, path = s.assets / "shaders/aether"] {
                    return std::make_unique<AetherGpu>(device, path);
                });
        }
        if (!wait && s.starting.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return false;
        }
        s.gpu = s.starting.get();
    }
    if (!s.gpu->ready()) {
        last.error = s.gpu->error();
        return false;
    }
    return true;
}

void Atmosphere::plants(const vegetation::Field& field, const vegetation::View& view,
                        const paint::GrassPass* grass) {
    state->field = &field;
    state->view = &view;
    state->grass = grass;
}

namespace {
// A few partly transmitting stems per metre, culled in the field's own spatial index.
// Fine foreground leaves remain in the front grass pass. Plants never seal the medium.
void vegetationMasks(const vegetation::Field& field, const vegetation::View& view,
                     const paint::GrassPass* grass, const fx::PlaneRect& area,
                     std::vector<fx::ObstacleShape>& shapes) {
    const auto emit = [&](WorldPoint from, WorldPoint to, double radius, float opacity) {
        shapes.push_back({.kind = fx::ObstacleKind::Segment,
                          .centre = from,
                          .to = to,
                          .radius = radius,
                          .coverage = opacity,
                          .collides = false});
    };
    const auto cell = [](double x) { return int(std::floor(x / vegetation::cellMetres)); };
    const auto bounds = area.expanded(field.reach);
    auto it = field.cells.lower_bound({cell(bounds.left), INT32_MIN});
    for (; it != field.cells.end() && it->first.first <= cell(bounds.right); ++it) {
        if (it->first.second < cell(bounds.top) || it->first.second > cell(bounds.bottom))
            continue;
        for (const auto& patch : it->second) {
            if (patch.plane != vegetation::Plane::Ground || view.frame.growth <= patch.activation)
                continue;
            const auto group = [&](vegetation::Range range, double height, bool flower) {
                for (auto k = range.first; k < range.first + range.count; ++k) {
                    auto root = field.roots[k];
                    if (!bounds.contains(root.x, root.y) || root.height <= 0)
                        continue;
                    root.height *= float(height);
                    const auto bend = vegetation::bendAt(root, patch.plane, view, field.flexibility);
                    const auto tip = vegetation::grassPoint(root, 1, view.frame.growth, bend);
                    emit({root.x, root.y}, {tip.x, tip.y}, flower ? .026 : .04, flower ? .13f : .07f);
                }
            };
            if (view.grassEnabled && !grass)
                group(patch.tufts, 1, false);
            if (view.flowers) {
                for (size_t j = 0; j < patch.flowers.size(); ++j)
                    group(patch.flowers[j], field.flowerHeights[j], true);
            }
        }
    }
    if (!grass || !grass->view || !grass->view->enabled || !grass->view->strips)
        return;
    for (const auto& object : grass->objects) {
        const auto& patch = object.patch;
        const auto& line = patch.surface.line;
        if (line.size() < 2 || patch.slices.empty() || line.back().x + object.x < area.left ||
            line.front().x + object.x > area.right)
            continue;
        const double left = patch.surface.arcAt(area.left - object.x);
        const double right = std::min(patch.surface.arcAt(area.right - object.x), line.back().arc);
        for (double s = std::max(0., std::floor(left * 8) / 8); s < right; s += .125) {
            const double width = patch.depth(s);
            if (!(width > 0) || !patch.allowed(s, width * .5))
                continue;
            const auto root = patch.surface.project(s, width * .5, width);
            if (!root.valid)
                continue;
            const double x = root.x + object.x, y = root.y + object.y;
            if (y < area.top || y - patch.style.height > area.bottom)
                continue;
            const double bend =
                grass->view->wind ? patch.style.windAmplitude *
                                        std::sin(s * 3 - grass->view->seconds * patch.style.frequency * 6.28)
                                  : 0.;
            emit({x, y}, {x + bend, y - patch.style.height * .66}, .05, .065f);
        }
    }
}
/// The beam of a lamp that shines one way, as the picture shows it.
struct Beam {
    double directionRad, apertureRad;
};
/// A cone turned into the depth is seen broader than it is, and from within all round: then there is none.
std::optional<Beam> beamInPicture(const paint::Lamp& lamp, double rise) {
    if (lamp.apertureRad <= 0) {
        return std::nullopt;
    }
    const auto& d = lamp.direction;
    // How much of its axis lies in the picture's plane, and of its half width across it
    const double flat = std::hypot(d[0], d[1]),
                 edge = std::sin(std::min(lamp.apertureRad / 2., std::numbers::pi / 2));
    if (edge >= flat) {
        return std::nullopt;
    }
    return Beam{std::atan2(d[1] + rise * d[2], d[0]), 2 * std::asin(edge / flat)};
}
} // namespace

void Atmosphere::begin(const fx::FrameContext& frame, const Environment& env,
                       paint::PainterlyRenderer& painter, const paint::Appearance& look,
                       std::span<const paint::ModelInstance> actors) {
    auto& s = *state;
    s.environment = env;
    s.cameraCut = frame.cameraCut;
    const auto& q = env.quality;
    plan = fx::worldTargets(frame, q);
    edges = {};
    s.cache.window = frame.output;
    const auto current = frame.current.camera.center, previous = frame.previous.camera.center;
    s.cache.pan = frame.cameraCut ? WorldPoint{} : WorldPoint{current.x - previous.x, current.y - previous.y};
    if (q.edges == fx::FogEdges::Low) {
        s.cache.release();
        s.foreground.reset();
    } else if (env.fog.density || env.fog.gradient) {
        s.cache.prepare(plan.visible, q.edges);
    }
    const auto& area = plan.extended;
    s.sources.clear();
    s.apertures.clear();
    for (const auto& lamp : look.lamps) {
        // of a strip its point nearest to the middle of the view
        const double half = lamp.stripLengthM / 2;
        const WorldPoint p{
            std::clamp((area.left + area.right) / 2, lamp.position.x - half, lamp.position.x + half),
            lamp.position.y};
        if (lamp.strength <= 0 || lamp.fogShare <= 0 || !area.contains(p.x, p.y)) {
            continue;
        }
        // Fog transfer sees the whole optical window, independently of surface reach and
        // shadow channels. Taper only the outer half of the off-screen simulation margin.
        const double outside = std::max({0., plan.visible.left - p.x, p.x - plan.visible.right,
                                         plan.visible.top - p.y, p.y - plan.visible.bottom});
        const double limit = frame.marginM;
        const double t = limit > 0 ? std::clamp(2. * (1. - outside / limit), 0., 1.) : 1.;
        const auto beam = beamInPicture(lamp, look.perspective.rise);
        s.sources.push_back({.id = lamp.id,
                             .shape = half > 0 ? fx::SourceShape::Segment : fx::SourceShape::Disc,
                             .position = {lamp.position.x - half, lamp.position.y},
                             .to = {lamp.position.x + half, lamp.position.y},
                             .radius = lamp.radiusM,
                             .colour = rgb(lamp.colour),
                             .intensity = lamp.strength * lamp.fogShare * t * t * (3. - 2. * t),
                             .directional = beam.has_value(),
                             .directionRad = beam ? beam->directionRad : 0,
                             .apertureRad = beam ? beam->apertureRad : 0,
                             .housingM = lamp.hoodM});
        if (lamp.carrier >= 0) {
            s.apertures.push_back(lamp.position);
        }
    }
    s.shapes.clear();
    if (q.actors && q.shadows && plan.transferOn) {
        painter.opticalCasters(actors, {area.left, area.right, area.top, area.bottom}, look.perspective.rise,
                               s.shapes);
    }
    casters = s.shapes.size();
    if (q.vegetation && q.shadows && plan.transferOn && s.field && s.view && q.step < 4) {
        vegetationMasks(*s.field, *s.view, s.grass, area, s.shapes);
    }
    plantCasters = s.shapes.size() - casters;
    s.field = nullptr;
    s.view = nullptr;
    s.grass = nullptr;
    if (env.wall) {
        s.shapes.push_back(*env.wall);
    }
    const auto sky = look.sky.value_or(paint::SkyLight{.towards = paint::sunlight(look.perspective)});
    const auto sun = sky.towards;
    const bool daylight = q.sun && plan.transferOn;
    const fx::MaskSettings masks{.level = q.level,
                                 .opacity = q.shadows ? q.coverage : 0.f,
                                 .towardsSun = {sun[0], sun[1] + look.perspective.rise * sun[2]},
                                 .sunlight = rgb(sky.directColour) * (daylight ? .22f * sky.direct : 0.f),
                                 .apertures = s.apertures,
                                 .deferFront = q.edges != fx::FogEdges::Low};
    inputs.sources = s.sources;
    inputs.obstacles = s.masks.prepare(plan, frame.frame, s.shapes, masks);
    if (s.environment.wall && inputs.particleSolids.contains) {
        // A gameplay query replaces the rasterised collision mask. Keep the extra
        // preview wall available to both particle systems in its exact geometry.
        inputs.obstacles.shapes = {&*s.environment.wall, 1};
    }
    s.settings = {};
    auto& settings = s.settings;
    settings.look.ambient = rgb(env.fog.colour);
    if (q.sun) {
        settings.look.ambient = settings.look.ambient * rgb(sky.ambientColour) * sky.ambient;
    }
    settings.look.scatterGain = q.scatter;
    settings.look.sigmaPlane = q.sigmaPlane;
    settings.thinKeep = q.thinKeep;
    settings.edges.sharpness = q.sharpness;
}

paint::AtmosphereLayer Atmosphere::draw(paint::Appearance& look, const fx::FrameProducts& effects,
                                        const fx::Medium& medium, const AdditionalEffects& extra) {
    auto& s = *state;
    const auto& env = s.environment;
    const auto& q = env.quality;
    auto& data = s.optical;
    data.frame = effects.frame;
    data.visible = effects.visible;
    data.simulated = effects.simulated;
    data.sources.assign(inputs.sources.begin(), inputs.sources.end());
    data.splats.clear();
    data.sprites.clear();
    data.ribbons.clear();
    // Effect files use HDR powers. Calibrate them once against the scene lamps.
    constexpr float exposure = .02f;
    const auto append = [&](const fx::FrameProducts& products) {
        for (const auto& sprite : products.sprites) {
            if (!extra.solo || *extra.solo == std::uint32_t(sprite.sortKey >> 40)) {
                data.sprites.push_back(sprite);
            }
        }
        for (const auto& ribbon : products.ribbons) {
#ifdef PRKOS_EFFECT_INSPECTION
            if (extra.solo && *extra.solo != ribbon.serial) {
                continue;
            }
#endif
            data.ribbons.push_back(ribbon);
        }
        if (extra.solo) {
            return;
        }
        for (auto source : products.sources) {
            if (!(source.id >> 63)) {
                continue; // World lamps were already collected exactly once.
            }
            source.intensity *= exposure;
            data.sources.push_back(source);
            if (source.alsoIn3D && !source.directional && source.shape == fx::SourceShape::Disc) {
                const auto c = source.colour;
                const paint::Lamp lamp{.position = source.position,
                                       .strength = float(source.intensity),
                                       .colour = {c.r, c.g, c.b},
                                       .id = source.id,
                                       .radiusM = source.radius};
                const auto first =
                    std::ranges::find_if(look.lamps, [](const auto& p) { return p.carrier < 0; });
                look.lamps.insert(first, lamp);
            }
        }
        for (auto splat : products.splats) {
            splat.emission = splat.emission * exposure;
            splat.density *= env.fog.smoke;
            splat.occlusion *= q.shadows ? q.coverage : 0;
            data.splats.push_back(splat);
        }
    };
    if (!extra.isolated && !extra.solo) {
        append(effects);
    }
    if (extra.products) {
        append(*extra.products);
    }
    lights = data.sources.size();
    const auto& base = extra.isolated && extra.medium ? *extra.medium : medium;
    const auto* second = !extra.isolated ? extra.medium : nullptr;
    const bool fog =
        !extra.solo && (env.fog.density || env.fog.gradient ||
                        (env.fog.smoke > 0 &&
                         (base.hasSmoke() || (second && second->hasSmoke()) ||
                          std::ranges::any_of(data.splats, [](const auto& v) { return v.density > 0; }))));
    if (!fog && data.sprites.empty() && data.ribbons.empty()) {
        last = {};
        return {};
    }
    if (!warm(true)) {
        return {};
    }
    const auto size = plan.composite.map.size;
    const auto* wall = env.wall ? &*env.wall : nullptr;
    const auto isFront = [](const auto& item) { return item.layer == fx::Layer::Front; };
    const bool rear =
        fog || !std::ranges::all_of(data.sprites, isFront) || !std::ranges::all_of(data.ribbons, isFront);
    const bool precise = rear && (!wall || !wall->hidesMedium || wall->kind == fx::ObstacleKind::Box) &&
                         s.cache.resolve(s.device, plan.visible, q.edges);
    const bool split =
        std::ranges::any_of(data.sprites, isFront) || std::ranges::any_of(data.ribbons, isFront);
    const auto makeLayer = [&] {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = Uint32(size.width);
        info.height = Uint32(size.height);
        info.layer_count_or_depth = info.num_levels = 1;
        return paint::Texture{SDL_CreateGPUTexture(s.device, &info), {s.device}};
    };
    if (!s.output || size != s.size) {
        s.foreground.reset();
        s.output = makeLayer();
        if (!s.output) {
            last.error = SDL_GetError();
            return {};
        }
        s.size = size;
    }
    if (split && !s.foreground) {
        s.foreground = makeLayer();
    }
    auto obstacles = inputs.obstacles;
    obstacles.shapes = {}; // The optical masks already contain the preview wall.
    paint::AtmosphereLayer layer{.image = s.output.get(), .foreground = split ? s.foreground.get() : nullptr};
    edges.preparing = s.cache.job.valid();
    if (precise && (!split || s.foreground)) {
        s.cache.bind(layer, plan.visible, wall);
        // Keep the entire optical solve intact, deferring only the camera-facing cut.
        obstacles.front = {};
        edges.mode = s.cache.active;
        edges.bytes = s.cache.bytes;
        edges.detailed = s.cache.detailed;
        edges.tiles = s.cache.tiles;
    } else if (rear && obstacles.front.empty()) {
        obstacles.front = s.masks.frontCover();
    }
    AetherGpuOptions options;
    options.readBack = false;
    options.temporal = q.reuse && q.lightLimit <= 160;
    options.cameraCut = s.cameraCut;
    options.reuseLighting = q.reuse;
    options.shadows = q.method;
    options.pictures = [&s](const auto& effect, int index) {
        return s.picture(effect.textures[std::size_t(index)]);
    };
    options.display.target = layer.image;
    options.display.foreground = layer.foreground;
    options.display.overlay = options.display.deferWait = true;
    options.display.directOverlay = true;
    options.smokeScale = .17f * env.fog.smoke;
    options.smokeCeiling = .53f * env.fog.smoke;
    options.extraSmoke = second;
    const AetherShadowBox box =
        env.wall ? AetherShadowBox{env.wall->centre, env.wall->halfSize} : AetherShadowBox{};
    if (inputs.obstacles.light.empty()) {
        options.shadowBoxes = std::span<const AetherShadowBox>{};
    } else if (!q.level && !casters && !plantCasters && env.wall && env.wall->kind == fx::ObstacleKind::Box &&
               q.coverage == 1 && env.wall->coverage == 1 && env.wall->blocksLight) {
        options.shadowBoxes = std::span(&box, 1);
    }
    s.settings.fog = fog ? fx::FogMode::Transfer : fx::FogMode::None;
    last = s.gpu->render(plan, data, obstacles, &base, s.settings, options);
    return last.ok ? layer : paint::AtmosphereLayer{};
}
} // namespace prkos::render
