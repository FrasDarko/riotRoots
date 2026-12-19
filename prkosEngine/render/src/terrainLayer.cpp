#include "prkos/render/terrainLayer.hpp"

#include "gpuResources.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"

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

namespace prkos::paint {
namespace {
namespace tp = terrain::paint;
using Clock = std::chrono::steady_clock;

constexpr int tilePixels = 256;
constexpr size_t textureBudgetBytes = size_t{96} << 20;
constexpr double uploadBudgetMs = 2; ///< Texture uploads per frame stop after this much time.
/// Tiles are painted ahead of a moving view as far as it moves in so many seconds (at most its own size),
/// so that they are ready when they come into it.
constexpr double leadSeconds = 0.6;
/// How quickly the view's velocity, from which the lead is taken, follows the camera, seconds.
constexpr double velocitySmoothing = 0.2;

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

constexpr int noMask = -1; ///< TileKey::mask of the terrain as it looks.

/// A tile: which contents (Generation::contents), as it looks or as which mask, which resolution, which cell
/// of the tile lattice.
struct TileKey {
    int contents, mask, level, ix, iy;
    auto operator<=>(const TileKey&) const = default;
};
double tileUnits(int level) {
    return tilePixels / tilePixelsPerUnit(level);
}

/// One terrain as the workers paint it. Immutable once published.
struct Generation {
    int id{};
    std::shared_ptr<const terrain::scene::Scene> scene;
    tp::PreparedScene prepared;
    std::shared_ptr<const TerrainShading> shading, maskShading; ///< As it looks, and as a mask.
    TerrainPlacement placement;
    double width{}, height{};                               ///< World size in units: no tiles outside it.
    std::shared_ptr<const terrain::contact::Layer> contact; ///< Null: none.
    int sceneId{};                                          ///< The generation that first had this scene.
    /// Where the contact layer changed since then, and the generation it last did.
    struct Change {
        std::array<double, 4> box{}; ///< Left, right, top, bottom, level metres.
        int id{};
    };
    std::map<std::pair<int, int>, Change> changes; ///< By block.

    /// Take the changes of the generation this one replaces, of the same scene, and add its own.
    void follow(const Generation& old) {
        sceneId = old.sceneId;
        changes = old.changes;
        const auto blocks = [](const auto& layer) {
            return layer ? std::span(layer->blocks) : decltype(std::span(layer->blocks)){};
        };
        const auto changed = [&](const terrain::contact::Layer& layer, const terrain::contact::Block& block) {
            const auto b = layer.drawn(block);
            auto& c = changes.try_emplace({block.x, block.y}, Change{b, 0}).first->second;
            c.box = {std::min(c.box[0], b[0]), std::max(c.box[1], b[1]), std::min(c.box[2], b[2]),
                     std::max(c.box[3], b[3])};
            c.id = id;
        };
        const auto compare = [&](const auto& layer, const auto& other) {
            for (const auto& block : blocks(layer)) {
                const auto* there = other ? other->at(block->x, block->y) : nullptr;
                if (there != block.get()) {
                    changed(*layer, *block);
                }
            }
        };
        compare(contact, old.contact);
        compare(old.contact, contact);
    }
    /// The generation in which what a tile shows last changed: tiles with the same one are the same.
    int contents(int level, int ix, int iy) const {
        const double size = tileUnits(level) / placement.unitsPerMetre;
        const double left = placement.origin.x + ix * size, top = placement.origin.y + iy * size;
        int last = sceneId;
        for (const auto& [block, change] : changes) {
            const auto& b = change.box;
            if (b[1] >= left && b[0] <= left + size && b[3] >= top && b[2] <= top + size) {
                last = std::max(last, change.id);
            }
        }
        return last;
    }
    /// Whether a tile shows this terrain as it is now.
    bool has(const TileKey& key) const {
        return key.contents == contents(key.level, key.ix, key.iy);
    }
};

struct Painted {
    TileKey key;
    tp::Surface surface; ///< With the constants that light it.
    std::shared_ptr<const TerrainShading> shading;
};

struct Tile {
    /// The surface, on the GPU device. Null: the tile is empty (no rock in it).
    Texture geometry, light, material;
    std::shared_ptr<const TerrainShading> shading;
    std::uint64_t lastDrawn{};
    size_t bytes{};
};
} // namespace

struct TerrainLayer::Impl {
    SDL_GPUDevice* device{};
    std::filesystem::path materialFolder;

    // ---- shared with the workers (guarded by mutex)
    std::mutex mutex;
    std::condition_variable wake;
    bool stopping = false;
    /// A scene waiting to be prepared, with the id its generation will get.
    std::shared_ptr<const terrain::scene::Scene> pendingScene;
    std::shared_ptr<const terrain::contact::Layer> pendingContact;
    TerrainPlacement pendingPlacement;
    int pendingId = 0;
    bool pendingClear = false;
    std::shared_ptr<const Generation> current;
    std::deque<TileKey> wanted; ///< Nearest to the view first.
    /// Being painted, or painted and waiting in `finished` to be uploaded: not asked for again.
    std::set<TileKey> painting;
    std::vector<Painted> finished;
    std::vector<std::jthread> workers;

    // ---- render thread only
    Detail detail = Detail::Full;
    int mask = noMask; ///< What tiles are painted as (TileKey::mask).
    int nextId = 1;
    int shownId = 0;        ///< The id of the last show(); 0 before the first.
    bool shownEmpty = true; ///< The last show() asked for nothing.
    std::map<TileKey, Tile> tiles;
    std::vector<TileKey> lastComplete; ///< The tiles of the last frame that had all of them.
    std::vector<TileKey> shown;        ///< What the last update chose to show, bottom first.
    std::vector<TerrainQuad> quads;    ///< The same, as prepare() lists them.
    std::uint64_t frame = 0;
    size_t textureBytes = 0;
    bool wasComplete = true; // nothing has been asked for yet
    /// Where the view was at the last update, and how fast it moves (metres per second, smoothed).
    std::optional<std::pair<WorldPoint, Clock::time_point>> lastView;
    WorldPoint velocity{};

    void work(std::stop_token stop) {
        // Painting must never take the processor from the thread that draws the frames.
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
        tp::PaintContext context;
        tp::Surface surface;
        std::unique_lock lock(mutex);
        while (true) {
            wake.wait(lock, [&] { return stopping || pendingScene || pendingClear || !wanted.empty(); });
            if (stopping || stop.stop_requested()) {
                return;
            }
            if (pendingScene || pendingClear) { // a new terrain comes first
                const auto scene = std::move(pendingScene);
                const auto contact = std::move(pendingContact);
                const TerrainPlacement placement = pendingPlacement;
                const int id = pendingId;
                pendingScene.reset();
                pendingContact.reset();
                pendingClear = false;
                wanted.clear();
                if (!scene) {
                    current.reset();
                    continue;
                }
                if (current && current->scene == scene && current->placement == placement) {
                    // the same rock: only what the buildings leave on it may have changed
                    auto next = std::make_shared<Generation>(*current);
                    next->id = id;
                    next->contact = contact;
                    next->follow(*current);
                    current = std::move(next);
                    continue;
                }
                const auto before = current; // (a new light or palette keeps what it prepared)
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
                generation->id = generation->sceneId = id;
                generation->scene = scene;
                generation->contact = contact;
                generation->prepared = tp::prepare(*scene, materialValue ? &*materialValue : nullptr,
                                                   before ? &before->prepared : nullptr);
                generation->shading =
                    std::make_shared<const TerrainShading>(terrainShading(generation->prepared));
                generation->maskShading =
                    std::make_shared<const TerrainShading>(terrainShading(generation->prepared, true));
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
            if (!generation || !generation->has(key)) {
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
            request.pixelsPerUnit = tilePixelsPerUnit(key.level);
            if (key.mask != noMask) {
                request.mode = tp::Mode::Mask;
                request.mask = static_cast<tp::MaskView>(key.mask);
            }
            request.contact = generation->contact.get();
            tp::paintSurface(generation->prepared, request, context, surface);
            lock.lock();
            finished.push_back(
                {key, surface, key.mask == noMask ? generation->shading : generation->maskShading});
        }
    }

    // the material is loaded once, outside the main lock (it takes a moment)
    std::mutex materialMutex;
    bool materialReady = false;
    std::optional<tp::Material> materialValue;

    /// Turn painted surfaces into textures, for at most uploadBudgetMs.
    size_t upload() {
        std::vector<Painted> ready;
        {
            std::lock_guard lock(mutex);
            ready.swap(finished);
        }
        const auto start = Clock::now();
        size_t count = 0;
        TextureUploads uploads(device); // one command buffer for all of them, submitted below
        for (size_t i = 0; i < ready.size(); i++) {
            if (millisecondsSince(start) > uploadBudgetMs) { // the rest next frame
                std::lock_guard lock(mutex);
                finished.insert(finished.end(), std::make_move_iterator(ready.begin() + i),
                                std::make_move_iterator(ready.end()));
                break;
            }
            Painted& p = ready[i];
            {
                std::lock_guard lock(mutex);
                painting.erase(p.key);
            }
            Tile tile;
            tile.lastDrawn = frame;
            const auto& alphas = p.surface.light;
            bool empty = true; // no rock in the tile: nothing to upload or draw
            for (size_t alpha = 3; alpha < alphas.size() && empty; alpha += 4) {
                empty = alphas[alpha] == 0;
            }
            if (!empty) {
                // On the device, submitted now: a pass recorded later this frame samples it.
                const auto w = static_cast<Uint32>(p.surface.width),
                           h = static_cast<Uint32>(p.surface.height);
                try {
                    tile.geometry = uploads.add(p.surface.geometry.data(), w, h,
                                                SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UNORM, 8, tile.bytes);
                    tile.light = uploads.add(p.surface.light.data(), w, h,
                                             SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, tile.bytes);
                    tile.material = uploads.add(p.surface.material.data(), w, h,
                                                SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4, tile.bytes);
                } catch (const std::exception& failure) {
                    SDL_Log("Terrain tile texture: %s", failure.what());
                    continue;
                }
                tile.shading = std::move(p.shading);
            }
            textureBytes += tile.bytes;
            if (auto old = tiles.find(p.key); old != tiles.end()) {
                textureBytes -= old->second.bytes;
            }
            tiles[p.key] = std::move(tile);
            count++;
        }
        uploads.submit();
        return count;
    }

    /// Release the least recently listed textures above the budget, never those on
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
    /// The tile `key` as prepare() lists it; none when it is empty.
    std::optional<TerrainQuad> quad(const TileKey& key, const Generation& g) const {
        const Tile& tile = tiles.at(key);
        if (!tile.geometry) {
            return std::nullopt;
        }
        const auto [a, b] = corners(key, g);
        return TerrainQuad{
            tile.geometry.get(),       tile.light.get(),  tile.material.get(), tile.shading.get(), a, b,
            g.placement.unitsPerMetre, g.placement.frontZ};
    }
    TerrainLayerStats update(const Camera& camera, const Viewport& viewport);
    std::shared_ptr<const Generation> drawn; ///< The terrain the last update showed.
};

std::array<float, 4> TerrainShading::light() const {
    const std::array<float, 3> level{block[4], block[5], block[6]}; // row 1: ambient, diffuse, shadow
    const bool material = block[4 * 4 + 2] == 1;                    // row 4: 1 with a material
    const auto ramp = std::span(block).subspan(rows * 4, material ? 256 * 3 : 0);
    return {level[0], level[1], level[2], rampLift(ramp, level, block[2])}; // row 0: towards the sun
}

float rampLift(std::span<const float> ramp, const std::array<float, 3>& light, double lightZ) {
    if (ramp.size() < 256 * 3) {
        return 0;
    }
    const auto luma = [&](double v) { // between the entries, as the painter would have them at v
        const double at = std::clamp(v / tp::VMAX, 0., 1.) * 255;
        const size_t i = std::min<size_t>(254, static_cast<size_t>(at));
        const auto entry = [&](size_t k) {
            return .299 * ramp[k * 3] + .587 * ramp[k * 3 + 1] + .114 * ramp[k * 3 + 2];
        };
        return entry(i) + (entry(i + 1) - entry(i)) * (at - double(i));
    };
    const double sun = light[1] * std::max(lightZ, 0.), lit = light[0] + sun,
                 shadowed = light[0] + sun * (1 - light[2]);
    const double left = luma(lit) > 0 ? luma(shadowed) / luma(lit) : 1;
    return left < 1 ? static_cast<float>(std::max(0., (left * lit - shadowed) / (1 - left))) : 0.f;
}

std::array<float, 4> defaultLevelLight() {
    static const std::array<float, 4> light = [] { // once: it is asked for every frame without rock
        const terrain::scene::Options options;
        auto stops = tp::Descriptor::defaultRamp();
        std::ranges::stable_sort(stops, {}, &tp::RampStop::v);
        std::vector<float> ramp(256 * 3);
        for (size_t i = 0; i < 256; i++) { // as the material's lookup table (prkos::terrain::paint::compile)
            const double v = double(i) / 255 * tp::VMAX;
            size_t k = 0;
            while (k + 2 < stops.size() && stops[k + 1].v < v) {
                k++;
            }
            const double t =
                std::clamp((v - stops[k].v) / std::max(1e-6, stops[k + 1].v - stops[k].v), 0., 1.);
            for (size_t c = 0; c < 3; c++) {
                ramp[i * 3 + c] =
                    static_cast<float>(stops[k].rgb[c] + (stops[k + 1].rgb[c] - stops[k].rgb[c]) * t);
            }
        }
        const std::array level{float(options.ambient), float(options.diffuse), float(options.shadow)};
        return std::array{level[0], level[1], level[2],
                          rampLift(ramp, level, terrain::scene::lightFromAngle(0)[2])};
    }();
    return light;
}

TerrainShading terrainShading(const terrain::paint::PreparedScene& prepared, bool mask) {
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
    // misc.z: 1 with the material's colour rule, 2 for the albedo of the OchreV1 look and 3 for its masks, 0
    // in Clay
    const double rule = k.ochre ? (mask ? 3 : 2) : k.material && !mask ? 1 : 0;
    put(4, k.holeGrey, k.toonSoft, rule, k.material ? k.material->cavityAmount : 0);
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

TerrainLayer::TerrainLayer(SDL_GPUDevice* device, const std::filesystem::path& assets, unsigned workers)
    : impl(std::make_unique<Impl>()) {
    if (!device) {
        throw std::runtime_error("TerrainLayer needs an SDL GPU device");
    }
    impl->device = device;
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

void TerrainLayer::show(std::shared_ptr<const terrain::scene::Scene> scene, TerrainPlacement placement,
                        std::shared_ptr<const terrain::contact::Layer> contact) {
    {
        std::lock_guard lock(impl->mutex);
        impl->pendingScene = std::move(scene);
        impl->pendingContact = std::move(contact);
        impl->pendingClear = !impl->pendingScene;
        impl->pendingPlacement = placement;
        impl->pendingId = impl->nextId++;
        impl->shownId = impl->pendingId;
        impl->shownEmpty = !impl->pendingScene;
    }
    impl->wasComplete = false; // until a prepare() has listed what was asked for
    impl->wake.notify_all();
}

void TerrainLayer::setDetail(Detail detail) {
    impl->detail = detail;
}

void TerrainLayer::setMask(std::optional<terrain::paint::MaskView> mask) {
    impl->mask = mask ? static_cast<int>(*mask) : noMask;
}

TerrainLayerStats TerrainLayer::prepare(const Camera& camera, const Viewport& viewport) {
    auto stats = impl->update(camera, viewport);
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
TerrainLayerStats TerrainLayer::Impl::update(const Camera& camera, const Viewport& viewport) {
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
    std::vector<TileKey> visible, ahead;
    if (g) {
        const double upm = g->placement.unitsPerMetre;
        const int level = terrainTileLevel(camera.pixelsPerMeter(viewport) / upm, m.detail);
        stats.pixelsPerUnit = tilePixelsPerUnit(level);
        WorldPoint a = camera.unproject({0, 0}, viewport);
        WorldPoint b = camera.unproject(
            {static_cast<double>(viewport.pixelWidth), static_cast<double>(viewport.pixelHeight)}, viewport);
        // how fast the view moves, from where it was at the last update
        const WorldPoint centre{(a.x + b.x) / 2, (a.y + b.y) / 2};
        const double viewW = b.x - a.x, viewH = b.y - a.y;
        if (m.lastView) {
            const double seconds = std::chrono::duration<double>(start - m.lastView->second).count();
            if (seconds > 0 && seconds < 0.25) {
                const double k = std::min(1.0, seconds / velocitySmoothing);
                m.velocity.x += ((centre.x - m.lastView->first.x) / seconds - m.velocity.x) * k;
                m.velocity.y += ((centre.y - m.lastView->first.y) / seconds - m.velocity.y) * k;
            } else {
                m.velocity = {}; // a pause or a jump of the view: no motion to go by
            }
        }
        m.lastView = {centre, start};
        const double size = tileUnits(level);
        const auto cell = [&](double metres, double origin) { return (metres - origin) * upm / size; };
        const double cx = (cell(a.x, g->placement.origin.x) + cell(b.x, g->placement.origin.x)) / 2;
        const double cy = (cell(a.y, g->placement.origin.y) + cell(b.y, g->placement.origin.y)) / 2;
        // the rock that casts shadows into the view: as far towards the light as the rays go (as the painter)
        const auto ray = g->shading->shadowRay();
        const double reach = g->shading->shadowLimits()[2] / upm;
        a.x += std::min(0.0, ray[0] * reach);
        b.x += std::max(0.0, ray[0] * reach);
        a.y += std::min(0.0, ray[1] * reach);
        b.y += std::max(0.0, ray[1] * reach);
        const int columns = static_cast<int>(std::ceil(g->width / size)),
                  rows = static_cast<int>(std::ceil(g->height / size));
        const auto cells = [&](WorldPoint from, WorldPoint to) {
            return std::array{
                std::max(0, static_cast<int>(std::floor(cell(from.x, g->placement.origin.x)))),
                std::max(0, static_cast<int>(std::floor(cell(from.y, g->placement.origin.y)))),
                std::min(columns - 1, static_cast<int>(std::floor(cell(to.x, g->placement.origin.x)))),
                std::min(rows - 1, static_cast<int>(std::floor(cell(to.y, g->placement.origin.y))))};
        };
        const auto [ix0, iy0, ix1, iy1] = cells(a, b);
        for (int iy = iy0; iy <= iy1; iy++) {
            for (int ix = ix0; ix <= ix1; ix++) {
                visible.push_back({g->contents(level, ix, iy), m.mask, level, ix, iy});
            }
        }
        // Painted ahead, not shown yet: a tile's width all round, and as far as the view moves in leadSeconds
        // on the side it moves to.
        const double tileM = size / upm;
        const double leadX = std::clamp(m.velocity.x * leadSeconds, -viewW, viewW);
        const double leadY = std::clamp(m.velocity.y * leadSeconds, -viewH, viewH);
        const auto [jx0, jy0, jx1, jy1] =
            cells({a.x - tileM + std::min(0.0, leadX), a.y - tileM + std::min(0.0, leadY)},
                  {b.x + tileM + std::max(0.0, leadX), b.y + tileM + std::max(0.0, leadY)});
        for (int iy = jy0; iy <= jy1; iy++) {
            for (int ix = jx0; ix <= jx1; ix++) {
                if (ix < ix0 || ix > ix1 || iy < iy0 || iy > iy1) {
                    ahead.push_back({g->contents(level, ix, iy), m.mask, level, ix, iy});
                }
            }
        }
        const auto nearest = [](double x, double y) {
            return [x, y](const TileKey& p, const TileKey& q) {
                return std::hypot(p.ix + 0.5 - x, p.iy + 0.5 - y) <
                       std::hypot(q.ix + 0.5 - x, q.iy + 0.5 - y);
            };
        };
        std::ranges::sort(visible, nearest(cx, cy));
        // those the view moves towards first
        std::ranges::sort(ahead, nearest(cx + leadX * upm / size, cy + leadY * upm / size));
    }
    std::vector<TileKey> missing;
    for (const TileKey& key : visible) {
        if (!m.tiles.contains(key)) {
            missing.push_back(key);
        }
    }
    bool asked = false;
    {
        std::lock_guard lock(m.mutex);
        m.wanted.clear();
        for (const TileKey& key : missing) {
            if (!m.painting.contains(key)) {
                m.wanted.push_back(key);
            }
        }
        for (const TileKey& key : ahead) {
            if (!m.tiles.contains(key) && !m.painting.contains(key)) {
                m.wanted.push_back(key);
            }
        }
        asked = !m.wanted.empty();
    }
    if (asked) {
        m.wake.notify_all();
    }

    // While tiles are missing, the last complete set stays underneath (also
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
        std::ranges::for_each(ahead, show); // out of view: for the depth of the shadows cast into it
    }
    std::set<TileKey> keep(visible.begin(), visible.end());
    keep.insert(ahead.begin(), ahead.end());
    if (missing.empty() && g) {
        m.lastComplete = visible;
        std::erase_if(m.tiles, [&](const auto& entry) { // what was replaced is no longer needed
            const bool stale = !g->has(entry.first);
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
    stats.prepareMs = millisecondsSince(start);
    return stats;
}

bool TerrainLayer::complete() const {
    return impl->wasComplete;
}
} // namespace prkos::paint
