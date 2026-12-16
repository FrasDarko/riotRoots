#include "riot/render/terrainLayer.hpp"

#include "gpuResources.hpp"
#include "riot/procgen/terrainPaint/painter.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace riot::paint {
namespace {
namespace tp = terrain::paint;
using Clock = std::chrono::steady_clock;

constexpr int tilePixels = 256;
constexpr int finestLevel = 1,
              coarsestLevel = -3; ///< Pixels per unit 2^level: 2 .. 1/8.
constexpr size_t textureBudgetBytes = size_t{96} << 20;
constexpr double uploadBudgetMs = 4; ///< Texture uploads per frame stop after this much time.

double millisecondsSince(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

std::string readText(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot read " + path.string());
    }
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}
tp::Texture readPng(const std::filesystem::path& path) {
    SDL_Surface* loaded = SDL_LoadPNG(path.string().c_str());
    if (!loaded) {
        throw std::runtime_error("cannot read " + path.string() + ": " + SDL_GetError());
    }
    SDL_Surface* rgba = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(loaded);
    if (!rgba) {
        throw std::runtime_error("cannot convert " + path.string() + ": " + SDL_GetError());
    }
    tp::Texture texture{rgba->w, rgba->h,
                        std::vector<std::uint8_t>(static_cast<size_t>(rgba->w) * rgba->h * 4)};
    for (int y = 0; y < rgba->h; y++) {
        const auto* row =
            static_cast<const std::uint8_t*>(rgba->pixels) + static_cast<size_t>(y) * rgba->pitch;
        std::copy_n(row, static_cast<size_t>(rgba->w) * 4,
                    texture.rgba.data() + static_cast<size_t>(y) * rgba->w * 4);
    }
    SDL_DestroySurface(rgba);
    return texture;
}
/// The terrain material of the asset folder: its descriptor and textures (baked
/// when not supplied).
tp::Material loadMaterial(const std::filesystem::path& folder) {
    const tp::Descriptor descriptor = tp::parseDescriptor(readText(folder / "material.jsonc"));
    const tp::Texture detail =
        descriptor.detail.image ? readPng(folder / *descriptor.detail.image) : tp::bakeDetail();
    const tp::Texture facets =
        descriptor.detail.facets.image ? readPng(folder / *descriptor.detail.facets.image) : tp::bakeFacets();
    return tp::compile(descriptor, &detail, &facets);
}

/// One terrain as the workers paint it. Immutable once published.
struct Generation {
    int id{};
    tp::PreparedScene prepared;
    std::shared_ptr<const TerrainShading> shading;
    TerrainPlacement placement;
    double width{}, height{}; ///< World size in units: no tiles outside it.
};

/// A tile: which terrain, which resolution, which cell of the tile lattice.
struct TileKey {
    int generation, level, ix, iy;
    bool surface; ///< Painted with its surface (TerrainLayer::prepare).
    auto operator<=>(const TileKey&) const = default;
};
double pixelsPerUnit(int level) {
    return std::ldexp(1.0, level);
}
double tileUnits(int level) {
    return tilePixels / pixelsPerUnit(level);
}

struct Painted {
    TileKey key;
    tp::Image image;     ///< For draw().
    tp::Surface surface; ///< For prepare(), with the constants that light it.
    std::shared_ptr<const TerrainShading> shading;
};

struct TextureDeleter {
    void operator()(SDL_Texture* texture) const {
        SDL_DestroyTexture(texture);
    }
};
struct Tile {
    /// For draw(): the picture. Null: the tile is empty (no rock in it), or painted for prepare().
    std::unique_ptr<SDL_Texture, TextureDeleter> texture;
    Texture geometry, light, material; ///< For prepare(): the surface, on the GPU device.
    std::shared_ptr<const TerrainShading> shading;
    std::uint64_t lastDrawn{};
    size_t bytes{};
};
} // namespace

struct TerrainLayer::Impl {
    SDL_Renderer* renderer;
    std::filesystem::path materialFolder;

    // ---- shared with the workers (guarded by mutex)
    std::mutex mutex;
    std::condition_variable wake;
    bool stopping = false;
    /// A scene waiting to be prepared, with the id its generation will get.
    std::shared_ptr<const terrain::scene::Scene> pendingScene;
    TerrainPlacement pendingPlacement;
    int pendingId = 0;
    bool pendingClear = false;
    std::shared_ptr<const Generation> current;
    std::deque<TileKey> wanted; ///< Nearest to the view first.
    std::set<TileKey> painting;
    std::vector<Painted> finished;
    std::vector<std::jthread> workers;

    // ---- render thread only
    double detail = detailScale(Detail::Half); ///< Share of the screen's resolution tiles are painted at.
    int nextId = 1;
    int shownId = 0;        ///< The id of the last show(); 0 before the first.
    bool shownEmpty = true; ///< The last show() asked for nothing.
    std::map<TileKey, Tile> tiles;
    std::vector<TileKey> lastComplete; ///< The tiles of the last frame that had all of them.
    std::vector<TileKey> shown;        ///< What the last update chose to show, bottom first.
    std::vector<TerrainQuad> quads;    ///< The same, for prepare().
    SDL_GPUDevice* device{};           ///< The renderer's, if it has one.
    std::uint64_t frame = 0;
    size_t textureBytes = 0;
    bool wasComplete = true; // nothing has been asked for yet

    void work(std::stop_token stop) {
        tp::PaintContext context;
        tp::Image image;
        tp::Surface surface;
        std::unique_lock lock(mutex);
        while (true) {
            wake.wait(lock, [&] { return stopping || pendingScene || pendingClear || !wanted.empty(); });
            if (stopping || stop.stop_requested()) {
                return;
            }
            if (pendingScene || pendingClear) { // a new terrain comes first
                const auto scene = std::move(pendingScene);
                const TerrainPlacement placement = pendingPlacement;
                const int id = pendingId;
                pendingScene.reset();
                pendingClear = false;
                wanted.clear();
                if (!scene) {
                    current.reset();
                    continue;
                }
                lock.unlock();
                {
                    std::lock_guard materialLock(materialMutex);
                    if (!materialReady) {
                        try {
                            materialValue = loadMaterial(materialFolder);
                        } catch (const std::exception& failure) {
                            SDL_Log("Terrain material: %s; painting without it", failure.what());
                        }
                        materialReady = true;
                    }
                }
                auto generation = std::make_shared<Generation>();
                generation->id = id;
                generation->prepared = tp::prepare(*scene, materialValue ? &*materialValue : nullptr);
                generation->shading =
                    std::make_shared<const TerrainShading>(terrainShading(generation->prepared));
                generation->placement = placement;
                generation->width = scene->world.width;
                generation->height = scene->world.height;
                lock.lock();
                if (id > (current ? current->id : 0) && !pendingScene) {
                    current = std::move(generation);
                }
                continue;
            }
            const TileKey key = wanted.front();
            wanted.pop_front();
            const auto generation = current;
            if (!generation || generation->id != key.generation) {
                continue;
            }
            painting.insert(key);
            lock.unlock();
            const double size = tileUnits(key.level);
            tp::TileRequest request;
            request.worldX = key.ix * size;
            request.worldY = key.iy * size;
            request.worldWidth = size;
            request.worldHeight = size;
            request.pixelsPerUnit = pixelsPerUnit(key.level);
            if (key.surface) {
                tp::paintSurface(generation->prepared, request, context, surface);
            } else {
                tp::paintTile(generation->prepared, request, context, image);
            }
            lock.lock();
            painting.erase(key);
            if (key.surface) {
                finished.push_back({key, {}, surface, generation->shading});
            } else {
                finished.push_back({key, image, {}, nullptr});
            }
        }
    }

    // the material is loaded once, outside the main lock (it takes a moment)
    std::mutex materialMutex;
    bool materialReady = false;
    std::optional<tp::Material> materialValue;

    /// Turn painted pictures into textures, for at most uploadBudgetMs.
    size_t upload() {
        std::vector<Painted> ready;
        {
            std::lock_guard lock(mutex);
            ready.swap(finished);
        }
        const auto start = Clock::now();
        size_t count = 0;
        for (size_t i = 0; i < ready.size(); i++) {
            if (millisecondsSince(start) > uploadBudgetMs) { // the rest next frame
                std::lock_guard lock(mutex);
                finished.insert(finished.end(), std::make_move_iterator(ready.begin() + i),
                                std::make_move_iterator(ready.end()));
                break;
            }
            Painted& p = ready[i];
            Tile tile;
            tile.lastDrawn = frame;
            const auto& alphas = p.key.surface ? p.surface.light : p.image.rgba;
            bool empty = true; // no rock in the tile: nothing to upload or draw
            for (size_t alpha = 3; alpha < alphas.size() && empty; alpha += 4) {
                empty = alphas[alpha] == 0;
            }
            if (!empty && p.key.surface) {
                // On the device, submitted now: a pass recorded later this frame samples it.
                const auto w = static_cast<Uint32>(p.surface.width),
                           h = static_cast<Uint32>(p.surface.height);
                try {
                    tile.geometry = uploadPixels(device, p.surface.geometry.data(), w, h,
                                                 SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UNORM, 8, tile.bytes);
                    tile.light = uploadPixels(device, p.surface.light.data(), w, h,
                                              SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, tile.bytes);
                    tile.material = uploadPixels(device, p.surface.material.data(), w, h,
                                                 SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, tile.bytes);
                } catch (const std::exception& failure) {
                    SDL_Log("Terrain tile texture: %s", failure.what());
                    continue;
                }
                tile.shading = std::move(p.shading);
            } else if (!empty) {
                SDL_Texture* texture =
                    SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                      p.image.width, p.image.height);
                if (!texture) {
                    SDL_Log("Terrain tile texture: %s", SDL_GetError());
                    continue;
                }
                SDL_UpdateTexture(texture, nullptr, p.image.rgba.data(), p.image.width * 4);
                SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
                SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
                tile.texture.reset(texture);
                tile.bytes = p.image.rgba.size();
            }
            textureBytes += tile.bytes;
            if (auto old = tiles.find(p.key); old != tiles.end()) {
                textureBytes -= old->second.bytes;
            }
            tiles[p.key] = std::move(tile);
            count++;
        }
        return count;
    }

    /// Release the least recently drawn textures above the budget, never those on
    /// screen.
    void evict(const std::set<TileKey>& keep) {
        if (textureBytes <= textureBudgetBytes) {
            return;
        }
        std::vector<std::pair<std::uint64_t, TileKey>> byAge;
        for (const auto& [key, tile] : tiles) {
            if (!keep.contains(key)) {
                byAge.push_back({tile.lastDrawn, key});
            }
        }
        std::ranges::sort(byAge);
        for (const auto& [age, key] : byAge) {
            if (textureBytes <= textureBudgetBytes * 3 / 4) {
                break;
            }
            textureBytes -= tiles.at(key).bytes;
            tiles.erase(key);
        }
    }

    /// Where the tile `key` lies in the level.
    static std::pair<WorldPoint, WorldPoint> corners(const TileKey& key, const Generation& g) {
        const double size = tileUnits(key.level), upm = g.placement.unitsPerMetre;
        const WorldPoint a{g.placement.origin.x + key.ix * size / upm,
                           g.placement.origin.y + key.iy * size / upm};
        return {a, {a.x + size / upm, a.y + size / upm}};
    }
    /// The tile `key` for prepare(): one painted for draw() shows its picture, already on the device.
    std::optional<TerrainQuad> quad(const TileKey& key, const Generation& g) const {
        const Tile& tile = tiles.at(key);
        const auto [a, b] = corners(key, g);
        if (tile.geometry) {
            return TerrainQuad{nullptr,
                               tile.geometry.get(),
                               tile.light.get(),
                               tile.material.get(),
                               tile.shading.get(),
                               a,
                               b,
                               g.placement.unitsPerMetre,
                               g.placement.frontZ};
        }
        auto* picture = tile.texture ? static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(
                                           SDL_GetTextureProperties(tile.texture.get()),
                                           SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr))
                                     : nullptr;
        if (!picture) {
            return std::nullopt;
        }
        return TerrainQuad{
            picture, nullptr, nullptr, nullptr, nullptr, a, b, g.placement.unitsPerMetre, g.placement.frontZ};
    }
    void drawTile(const TileKey& key, const Generation& g, const Camera& camera, const Viewport& viewport) {
        const Tile& tile = tiles.at(key);
        if (!tile.texture) {
            return;
        }
        const auto [a, b] = corners(key, g);
        const PixelPoint p = camera.project(a, viewport), q = camera.project(b, viewport);
        // whole pixels, so neighbouring tiles share their edges exactly
        const float x0 = std::floor(static_cast<float>(p.x) + 0.5f),
                    y0 = std::floor(static_cast<float>(p.y) + 0.5f);
        const float x1 = std::floor(static_cast<float>(q.x) + 0.5f),
                    y1 = std::floor(static_cast<float>(q.y) + 0.5f);
        const SDL_FRect target{x0, y0, x1 - x0, y1 - y0};
        SDL_RenderTexture(renderer, tile.texture.get(), nullptr, &target);
    }
    TerrainLayerStats update(const Camera& camera, const Viewport& viewport, bool surface);
    std::shared_ptr<const Generation> drawn; ///< The terrain the last update showed.
};

TerrainShading terrainShading(const terrain::paint::PreparedScene& prepared) {
    namespace tp = terrain::paint;
    const tp::Shading k = tp::shading(prepared);
    TerrainShading shading;
    const auto put = [&block = shading.block](size_t row, double x, double y, double z, double w) {
        block[row * 4] = static_cast<float>(x);
        block[row * 4 + 1] = static_cast<float>(y);
        block[row * 4 + 2] = static_cast<float>(z);
        block[row * 4 + 3] = static_cast<float>(w);
    };
    const auto colour = [&put](size_t row, const tp::Colour& c) { put(row, c[0], c[1], c[2], 0); };
    const double lxy = std::hypot(k.light[0], k.light[1]);
    put(0, k.light[0], k.light[1], k.light[2], lxy != 0 ? lxy : 1);
    put(1, k.ambient, k.diffuse, k.shadow, k.bounce);
    put(2, k.sky, k.skyRim, k.skyRimPower, k.toonSteps);
    put(3, k.holeSky, k.holeUp, k.holeAmbient, k.holeCool);
    put(4, k.holeGrey, k.toonSoft, k.material ? 1 : 0, k.material ? k.material->cavityAmount : 0);
    colour(5, k.bounceColour);
    colour(6, k.skyColour);
    colour(7, k.holeColour);
    if (const tp::Material* m = k.material) {
        colour(8, m->red);
        colour(9, m->gold);
        colour(10, m->stainTint);
        colour(11, m->cavityTint);
        colour(12, m->satDust);
        put(13, m->stainFade[0], m->stainFade[1], tp::VMAX, 0);
        std::copy_n(m->lut.begin(), std::min<size_t>(m->lut.size(), 256 * 3),
                    shading.block.begin() + TerrainShading::rows * 4);
    }
    put(14, k.shadows.step[0], k.shadows.step[1], k.shadows.step[2], k.shadows.bias);
    put(15, k.nearest, k.zMin, k.shadows.reach, 0);
    return shading;
}

TerrainLayer::TerrainLayer(SDL_Renderer* renderer, const std::filesystem::path& assets, unsigned workers)
    : impl(std::make_unique<Impl>()) {
    impl->renderer = renderer;
    impl->device = static_cast<SDL_GPUDevice*>(SDL_GetPointerProperty(
        SDL_GetRendererProperties(renderer), SDL_PROP_RENDERER_GPU_DEVICE_POINTER, nullptr));
    impl->materialFolder = assets / "materials" / "terrain" / "gen";
    if (!std::filesystem::exists(impl->materialFolder / "material.jsonc")) {
        throw std::runtime_error("terrain material missing: " +
                                 (impl->materialFolder / "material.jsonc").string());
    }
    const unsigned count = workers ? workers
                                   : std::max(1u, std::thread::hardware_concurrency() > 1
                                                      ? std::thread::hardware_concurrency() - 1
                                                      : 1u);
    for (unsigned i = 0; i < count; i++) {
        impl->workers.emplace_back([this](std::stop_token stop) { impl->work(stop); });
    }
}

TerrainLayer::~TerrainLayer() {
    {
        std::lock_guard lock(impl->mutex);
        impl->stopping = true;
    }
    impl->wake.notify_all();
    impl->workers.clear(); // joins
}

void TerrainLayer::show(std::shared_ptr<const terrain::scene::Scene> scene, TerrainPlacement placement) {
    {
        std::lock_guard lock(impl->mutex);
        impl->pendingScene = std::move(scene);
        impl->pendingClear = !impl->pendingScene;
        impl->pendingPlacement = placement;
        impl->pendingId = impl->nextId++;
        impl->shownId = impl->pendingId;
        impl->shownEmpty = !impl->pendingScene;
    }
    impl->wasComplete = false; // until a draw has shown what was asked for
    impl->wake.notify_all();
}

void TerrainLayer::setDetail(Detail detail) {
    impl->detail = detailScale(detail);
}

TerrainLayerStats TerrainLayer::draw(const Camera& camera, const Viewport& viewport) {
    const auto start = Clock::now();
    auto stats = impl->update(camera, viewport, false);
    for (const auto& key : impl->shown) {
        impl->drawTile(key, *impl->drawn, camera, viewport);
    }
    stats.drawMs = millisecondsSince(start);
    return stats;
}

TerrainLayerStats TerrainLayer::prepare(const Camera& camera, const Viewport& viewport) {
    if (!impl->device) {
        throw std::runtime_error("TerrainLayer::prepare needs a renderer on an SDL GPU device");
    }
    auto stats = impl->update(camera, viewport, true);
    for (const auto& key : impl->shown) {
        if (auto tile = impl->quad(key, *impl->drawn)) {
            impl->quads.push_back(*tile);
        }
    }
    return stats;
}

std::span<const TerrainQuad> TerrainLayer::quads() const {
    return impl->quads;
}

// Paint and upload what the view needs, and choose the tiles to show.
TerrainLayerStats TerrainLayer::Impl::update(const Camera& camera, const Viewport& viewport, bool surface) {
    const auto start = Clock::now();
    Impl& m = *this;
    m.frame++;
    m.quads.clear();
    m.shown.clear();
    TerrainLayerStats stats;
    stats.uploaded = m.upload();

    std::shared_ptr<const Generation> g;
    {
        std::lock_guard lock(m.mutex);
        g = m.current;
    }
    std::vector<TileKey> visible;
    if (g) {
        const double upm = g->placement.unitsPerMetre;
        const double screen = camera.pixelsPerMeter(viewport) / upm; // pixels per unit on screen
        int level = finestLevel;
        while (level > coarsestLevel && pixelsPerUnit(level - 1) >= screen * 0.7 * m.detail) {
            level--;
        }
        stats.pixelsPerUnit = pixelsPerUnit(level);
        WorldPoint a = camera.unproject({0, 0}, viewport);
        WorldPoint b = camera.unproject(
            {static_cast<double>(viewport.pixelWidth), static_cast<double>(viewport.pixelHeight)}, viewport);
        const double size = tileUnits(level);
        const auto cell = [&](double metres, double origin) { return (metres - origin) * upm / size; };
        const double cx = (cell(a.x, g->placement.origin.x) + cell(b.x, g->placement.origin.x)) / 2;
        const double cy = (cell(a.y, g->placement.origin.y) + cell(b.y, g->placement.origin.y)) / 2;
        if (surface) { // the rock that casts shadows into the view, on the side of the light (as the painter)
            const auto ray = g->shading->shadowRay();
            const double reach = g->shading->shadowLimits()[2] / upm;
            a.x -= ray[0] < -0.05f ? reach : 0;
            b.x += ray[0] > 0.05f ? reach : 0;
            a.y -= ray[1] < -0.05f ? reach : 0;
            b.y += ray[1] > 0.05f ? reach : 0;
        }
        const int ix0 = std::max(0, static_cast<int>(std::floor(cell(a.x, g->placement.origin.x))));
        const int iy0 = std::max(0, static_cast<int>(std::floor(cell(a.y, g->placement.origin.y))));
        const int ix1 = std::min(static_cast<int>(std::ceil(g->width / size)) - 1,
                                 static_cast<int>(std::floor(cell(b.x, g->placement.origin.x))));
        const int iy1 = std::min(static_cast<int>(std::ceil(g->height / size)) - 1,
                                 static_cast<int>(std::floor(cell(b.y, g->placement.origin.y))));
        for (int iy = iy0; iy <= iy1; iy++) {
            for (int ix = ix0; ix <= ix1; ix++) {
                visible.push_back({g->id, level, ix, iy, surface});
            }
        }
        std::ranges::sort(visible, [&](const TileKey& p, const TileKey& q) {
            return std::hypot(p.ix + 0.5 - cx, p.iy + 0.5 - cy) <
                   std::hypot(q.ix + 0.5 - cx, q.iy + 0.5 - cy);
        });
    }
    std::vector<TileKey> missing;
    for (const TileKey& key : visible) {
        if (!m.tiles.contains(key)) {
            missing.push_back(key);
        }
    }
    {
        std::lock_guard lock(m.mutex);
        m.wanted.clear();
        for (const TileKey& key : missing) {
            if (!m.painting.contains(key)) {
                m.wanted.push_back(key);
            }
        }
    }
    if (!missing.empty()) {
        m.wake.notify_all();
    }

    // While tiles are missing, the last complete picture stays underneath (also
    // one of a replaced terrain: it is drawn where that terrain was, with the
    // current placement).
    m.drawn = g;
    const auto show = [&](const TileKey& key) {
        if (const auto found = m.tiles.find(key); found != m.tiles.end()) {
            found->second.lastDrawn = m.frame;
            m.shown.push_back(key);
        }
    };
    if (!missing.empty() && g) {
        std::ranges::for_each(m.lastComplete, show);
    }
    if (g) {
        std::ranges::for_each(visible, show);
    }
    std::set<TileKey> keep(visible.begin(), visible.end());
    if (missing.empty() && g) {
        m.lastComplete = visible;
        std::erase_if(m.tiles, [&](const auto& entry) { // a replaced terrain is no longer needed
            const bool stale = entry.first.generation != g->id;
            m.textureBytes -= stale ? entry.second.bytes : 0;
            return stale;
        });
    }
    keep.insert(m.lastComplete.begin(), m.lastComplete.end());
    m.evict(keep);
    // Complete once the terrain of the last show() is prepared and fully painted, or, after show(null),
    // once the previous terrain is gone.
    const bool settled = m.shownEmpty ? !g : (g && g->id == m.shownId);
    m.wasComplete = settled && missing.empty();

    stats.visible = visible.size();
    stats.missing = missing.size();
    stats.textures = m.tiles.size();
    stats.textureBytes = m.textureBytes;
    stats.drawMs = millisecondsSince(start);
    return stats;
}

bool TerrainLayer::complete() const {
    return impl->wasComplete;
}
} // namespace riot::paint
