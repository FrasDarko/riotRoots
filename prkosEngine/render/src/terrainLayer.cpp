#include "prkos/render/terrainLayer.hpp"

#include "gpuResources.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"
#include "prkos/sokrat/coverage.hpp"
#include "terrainDemand.hpp"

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
#include <tuple>
#include <vector>

namespace prkos::paint {
namespace {
namespace tp = terrain::paint;
using Clock = std::chrono::steady_clock;

constexpr int tilePixels = terrainTilePixels;
constexpr int triesPerTile = 3; ///< A tile that could not be painted or uploaded so often is given up.
/// Texture uploads of a frame stop after this much time, but not before so many tiles: a GPU that is behind
/// makes any call that hands it work wait, and that says nothing about what the uploads cost.
constexpr double uploadBudgetMs = 2;
constexpr size_t uploadAtLeast = 4;
/// How far ahead a moving view is foreseen, seconds (sokrat::MovingView), and how quickly its speed follows
/// the camera.
constexpr double horizonSeconds = 0.6, speedSmoothing = 0.08;
/// A tile that would be seen for less than so long is not painted.
constexpr double worthSeconds = 0.1;
/// A tile that will be late by more than so many times the painting of one gets a coarser one first
/// (TerrainPolicy::interim), so many levels below it.
constexpr double interimLateness = 1.5;
constexpr int interimLevels = 2;
/// Painted tiles that wait for their upload: with so many the workers wait too.
constexpr size_t mostUnsent = 48;
/// Textures of released tiles that wait to be filled again: what the budget leaves, or so many at least.
constexpr size_t freeTextureBytes = 16 * terrainTileBytes;
/// Coarser tiles taken for want of room are given up again once the finer ones would leave this share free.
constexpr double roomToSpare = .2;
constexpr double firstPaintSeconds = 0.05; ///< What a tile takes, until some were measured.
constexpr int tileLevels = finestTileLevel - coarsestTileLevel + 1;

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
/// The places of tiles of every level in one grid of whole cells: the tiles of the finest level.
sokrat::Cells cellsOf(const TileKey& key) {
    return cellsOfTile(key.level, key.ix, key.iy);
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
    TileKey key{};
    tp::Surface surface{};                           ///< With the constants that light it.
    std::shared_ptr<const TerrainShading> shading{}; ///< Null: not painted, the terrain had changed.
    Clock::time_point started{}, done{};             ///< The painting.
    std::string problem{};                           ///< Why there is no surface: the painter threw.
};

struct Tile {
    /// The surface, on the GPU device. Null: the tile is empty (no rock in it).
    Texture geometry, light, material;
    std::shared_ptr<const TerrainShading> shading;
    std::uint64_t upload{}; ///< Which upload filled them (TerrainQuad::upload).
    std::uint64_t lastDrawn{};
    std::uint64_t lastSeen{}; ///< The last update that had it in view; 0: none yet.
    size_t bytes{};
};

/// A tile as an update chose it, for prepare() to list (TerrainQuad).
struct Listed {
    TileKey key;
    sokrat::Cells part{}; ///< What of it is drawn; empty: all of it.
    bool drawn = true, casts = true;
};
/// A tile that may stand in for others.
struct Stand {
    TileKey key;
    enum class Kind {
        Resident,
        Earlier,
        Outdated
    } kind{}; ///< Resident first: what it is wherever it was found.
};
/// The life of a tile that is not usable or not seen yet (TilePace).
struct Life {
    Clock::time_point asked{}, usable{};
    std::optional<Clock::time_point> seen{};
    bool ready{};
};
double milliseconds(Clock::time_point from, Clock::time_point to) {
    return std::chrono::duration<double, std::milli>(to - from).count();
}
} // namespace

struct TerrainLayer::Impl {
    SDL_GPUDevice* device{};
    std::filesystem::path materialFolder;
    TilePainter painter; ///< Set before the workers start.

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
    std::deque<TileKey> wanted; ///< In the order of the last plan.
    /// Being painted, since when, or painted and waiting in `finished` to be uploaded: not asked for again.
    std::map<TileKey, Clock::time_point> painting;
    std::vector<Painted> finished;
    std::vector<tp::Surface> spareSurfaces; ///< Uploaded ones, to be painted into again.
    std::vector<std::jthread> workers;

    // ---- render thread only
    Detail detail = Detail::Full;
    int mask = noMask; ///< What tiles are painted as (TileKey::mask).
    int nextId = 1;
    int shownId = 0;                   ///< The id of the last show(); 0 before the first.
    bool shownEmpty = true;            ///< The last show() asked for nothing.
    std::optional<TextureStore> store; ///< Of the tiles' textures; set with the device.
    std::map<TileKey, Tile> tiles;
    TerrainPolicy policy;
    std::vector<TileKey> lastComplete; ///< The tiles of the last frame that had all of them.
    std::vector<Listed> shown;         ///< What the last update chose to show.
    std::vector<TerrainQuad> quads;    ///< The same, as prepare() lists them.
    /// The terrain kept as a whole (TerrainPolicy::resident): its tiles, of which generation and mask, and
    /// how it stands.
    std::vector<TileKey> residentKeys;
    int residentFor = 0, residentMask = noMask;
    size_t residentBudget = 0;
    TerrainResident resident;
    size_t residentTextureBytes = 0;
    std::map<TileKey, int> failures; ///< How often a tile could not be made.
    std::string refusal;             ///< Why the GPU had none.
    size_t refusedAbove = SIZE_MAX;  ///< The GPU had no room for more than this besides the resident tiles.
    int coarser = 0;                 ///< The view takes tiles so many levels coarser, for want of room.
    std::set<TileKey> onTheWay;      ///< Being painted or waiting for their upload, as of this update.
    // what stands in for late tiles, rebuilt by every update that has some
    std::vector<Stand> stands;
    std::vector<sokrat::Source> sources;
    sokrat::Cover covering;
    // the life of the tiles (TerrainPolicy::trace)
    TilePace pace;
    std::map<TileKey, Life> lives;
    std::uint64_t frame = 0;
    size_t textureBytes = 0;
    std::uint64_t uploadsMade = 0;
    bool wasComplete = true; // nothing has been asked for yet
    // what the view needs and in which order it is painted (demand(), plan())
    sokrat::MovingSpeed speed{speedSmoothing}; ///< Of the view's edges, cells per second.
    std::optional<Clock::time_point> lastUpdate;
    std::vector<TileWish> wishes;
    std::vector<TileKey> wishKeys; ///< Of the same tiles.
    std::vector<TileKey> interims; ///< Coarser tiles wanted before those that will be late; held ones too.
    std::vector<sokrat::Job> jobs;
    std::vector<TileKey> jobKeys; ///< By sokrat::Job::id.
    std::vector<bool> jobNow; ///< The same for the first of them, the wishes: whether this frame needs it.
    std::vector<double> freeIn, lateness;
    sokrat::WorkPlan workPlan;
    std::array<double, tileLevels> paintSeconds = [] {
        std::array<double, tileLevels> all{};
        all.fill(firstPaintSeconds);
        return all;
    }(); ///< What a tile of each level takes a worker, by those painted last.
    double& paintTime(int level) {
        return paintSeconds[size_t(level - coarsestTileLevel)];
    }

    void work(std::stop_token stop) {
        // Painting must never take the processor from the thread that draws the frames.
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
        tp::PaintContext context;
        tp::Surface surface;
        std::unique_lock lock(mutex);
        while (true) {
            wake.wait(lock, [&] {
                return stopping || pendingScene || pendingClear ||
                       (!wanted.empty() && finished.size() < mostUnsent);
            });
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
            if (!generation) {
                continue;
            }
            painting.emplace(key, Clock::now());
            if (!spareSurfaces.empty()) {
                surface = std::move(spareSurfaces.back());
                spareSurfaces.pop_back();
            }
            // The drawing thread waits for this lock, and the system may put this thread aside for long at
            // any moment: nothing that takes time happens while it is held.
            lock.unlock();
            Painted painted = paint(*generation, key, std::move(surface), context);
            surface = {};
            lock.lock();
            painting[key] = {}; // it keeps no worker busy any more
            finished.push_back(std::move(painted));
        }
    }
    /// Paint a tile into `surface`, whose memory it uses again. Without a problem, and empty, where the
    /// terrain has changed since the tile was asked for: upload() leaves it out.
    Painted paint(const Generation& g, const TileKey& key, tp::Surface surface, tp::PaintContext& context) {
        Painted painted{.key = key, .surface = std::move(surface), .started = Clock::now()};
        if (g.has(key)) {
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
            request.contact = g.contact.get();
            try {
                painter(g.prepared, request, context, painted.surface);
            } catch (const std::exception& failure) {
                painted.problem = *failure.what() ? failure.what() : "unknown";
            }
            painted.shading = key.mask == noMask ? g.shading : g.maskShading;
        }
        painted.done = Clock::now();
        return painted;
    }

    // the material is loaded once, outside the main lock (it takes a moment)
    std::mutex materialMutex;
    bool materialReady = false;
    std::optional<tp::Material> materialValue;

    /// Turn painted surfaces into textures, for at most uploadBudgetMs.
    size_t upload() {
        std::vector<Painted> ready;
        std::shared_ptr<const Generation> now;
        {
            std::lock_guard lock(mutex);
            ready.swap(finished);
            now = current;
        }
        if (ready.size() >= mostUnsent) {
            wake.notify_all(); // the workers waited for this
        }
        if (ready.size() > 1) { // there may be more than this frame takes
            std::ranges::stable_sort(ready, {}, [this](const Painted& p) { return importance(p.key); });
        }
        const auto start = Clock::now();
        size_t count = 0, done = 0;
        for (; done < ready.size() && (done < uploadAtLeast || millisecondsSince(start) <= uploadBudgetMs);
             done++) {
            Painted& p = ready[done];
            if (!p.shading || !now || !now->has(p.key)) { // of a terrain replaced while it was painted
                pace.outdated += policy.trace;
                lives.erase(p.key);
                continue;
            }
            Tile tile;
            if (!p.problem.empty() || !makeTile(p, tile)) {
                if (p.problem.empty() && !isResident(p.key)) {
                    noRoom(); // asked for again once there is
                } else {
                    if (failures.empty()) { // the first says why; there may be hundreds
                        SDL_Log("A tile of the terrain could not be made: %s",
                                (p.problem.empty() ? refusal : p.problem).c_str());
                    }
                    failures[p.key]++;
                }
                pace.failed += policy.trace;
                lives.erase(p.key);
                continue;
            }
            double& usual = paintTime(p.key.level);
            usual += (std::chrono::duration<double>(p.done - p.started).count() - usual) * .1;
            tile.lastDrawn = frame;
            textureBytes += tile.bytes;
            if (auto old = tiles.find(p.key); old != tiles.end()) {
                release(old->second);
            }
            tiles[p.key] = std::move(tile);
            count++;
            if (policy.trace) {
                noteUsable(p);
            }
        }
        if (!ready.empty()) {
            std::lock_guard lock(mutex);
            for (size_t i = 0; i < done; i++) {
                painting.erase(ready[i].key);
                if (spareSurfaces.size() < workers.size()) {
                    spareSurfaces.push_back(std::move(ready[i].surface));
                }
            }
            finished.insert(finished.end(), std::make_move_iterator(ready.begin() + std::ptrdiff_t(done)),
                            std::make_move_iterator(ready.end())); // the rest next frame
        }
        store->submit();
        return count;
    }
    bool isResident(const TileKey& key) const {
        return std::ranges::find(residentKeys, key) != residentKeys.end();
    }
    /// The textures of the tiles besides the resident ones, and the most they may take.
    size_t heldBytes() const {
        return textureBytes - std::min(textureBytes, residentTextureBytes);
    }
    size_t mostBytes() const {
        return std::min(policy.mostBytes, refusedAbove);
    }
    /// The GPU refused a texture: from now on no more is painted than it had room for.
    void noRoom() {
        if (heldBytes() < refusedAbove) {
            refusedAbove = heldBytes();
            SDL_Log("The GPU has no room for more than %.0f MiB of rock in view: %s",
                    double(refusedAbove) / (1 << 20), refusal.c_str());
        }
    }
    /// What a painted tile is to the view of the last update, the most important first: what stands in for
    /// others, what is in view, what shadows it, what will be needed, the rest.
    int importance(const TileKey& key) const {
        if (isResident(key) || std::ranges::find(interims, key) != interims.end()) {
            return 0;
        }
        const auto found = std::ranges::find(wishKeys, key);
        if (found == wishKeys.end()) {
            return 4;
        }
        const TileWish& wish = wishes[size_t(found - wishKeys.begin())];
        return !wish.now ? 3 : wish.use == sokrat::Use::View && wish.needed <= 0 ? 1 : 2;
    }
    /// The textures of a painted tile, filled by the store's next submit(): a pass recorded later this frame
    /// samples them. @return False when they could not be made.
    bool makeTile(Painted& p, Tile& tile) {
        const auto& alphas = p.surface.light;
        bool empty = true; // no rock in the tile: nothing to upload or draw
        for (size_t alpha = 3; alpha < alphas.size() && empty; alpha += 4) {
            empty = alphas[alpha] == 0;
        }
        if (empty) {
            return true;
        }
        const auto w = static_cast<Uint32>(p.surface.width), h = static_cast<Uint32>(p.surface.height);
        try {
            tile.geometry =
                store->add(p.surface.geometry.data(), w, h, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UNORM, 8);
            tile.light = store->add(p.surface.light.data(), w, h, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4);
            tile.material =
                store->add(p.surface.material.data(), w, h, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4);
        } catch (const std::exception& failure) {
            refusal = failure.what();
            release(tile);
            return false;
        }
        tile.bytes = size_t{w} * h * 16;
        tile.upload = ++uploadsMade;
        tile.shading = p.shading;
        return true;
    }
    /// Make the textures of the budget now, while the terrain loads: the first views fill it anyway.
    void makeTextures() {
        const size_t budget = std::min(policy.textureBytes, mostBytes());
        store->keepFree(budget > textureBytes ? budget - textureBytes : 0);
        const size_t count =
            (budget - std::min(budget, textureBytes + store->freeBytes())) / terrainTileBytes;
        const Uint32 n = terrainTilePixels;
        try {
            for (size_t i = 0; i < count; i++) {
                store->prepare(1, n, n, SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UNORM, 8);
                store->prepare(2, n, n, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 4);
            }
        } catch (const std::exception& failure) { // tiles make their own, or wait
            SDL_Log("Textures for the terrain: %s", failure.what());
        }
    }
    /// Give a tile's textures back. It must not be listed any more.
    void release(Tile& tile) {
        store->giveBack(std::move(tile.geometry));
        store->giveBack(std::move(tile.light));
        store->giveBack(std::move(tile.material));
        textureBytes -= tile.bytes;
        tile = {};
    }

    // ---- the life of the tiles (TilePace)
    void noteUsable(const Painted& p) {
        const auto now = Clock::now();
        const auto found = lives.find(p.key);
        if (found == lives.end()) {
            return; // asked for before the trace began
        }
        Life& life = found->second;
        life.usable = now;
        life.ready = true;
        pace.finished++;
        pace.queue.add(milliseconds(life.asked, p.started));
        pace.paint.add(milliseconds(p.started, p.done));
        pace.upload.add(milliseconds(p.done, now));
        pace.ready.add(milliseconds(life.asked, now));
        if (life.seen) { // it was needed before it was there
            pace.spare.add(milliseconds(now, *life.seen));
            lives.erase(found);
        }
    }
    /// The tile `key` is in view.
    void noteSeen(const TileKey& key, Clock::time_point now) {
        if (const auto held = tiles.find(key); held != tiles.end()) {
            Tile& tile = held->second;
            pace.seenAgain += tile.lastSeen != 0 && tile.lastSeen + 1 < frame;
            tile.lastSeen = frame;
        }
        if (const auto found = lives.find(key); found != lives.end() && !found->second.seen) {
            found->second.seen = now;
            if (found->second.ready) {
                pace.spare.add(milliseconds(found->second.usable, now));
                lives.erase(found);
            }
        }
    }
    void noteReleased(const TileKey& key, const Tile& tile) {
        if (policy.trace) {
            pace.neverSeen += tile.lastSeen == 0;
            lives.erase(key);
        }
    }
    /// The requests of this update (`wanted`, with the mutex held): a life begins with the first one, and is
    /// cancelled when the view no longer asks before the painting began.
    void noteRequests(Clock::time_point now) {
        std::set<TileKey> asked(wanted.begin(), wanted.end());
        for (const TileKey& key : wanted) {
            lives.try_emplace(key, Life{.asked = now});
        }
        pace.open = 0;
        std::erase_if(lives, [&](const auto& entry) {
            if (entry.second.ready) {
                return false;
            }
            const bool gone = !asked.contains(entry.first) && !painting.contains(entry.first);
            pace.cancelled += gone;
            pace.open += !gone;
            return gone;
        });
    }

    void drop(const TileKey& key) {
        const auto tile = tiles.find(key);
        noteReleased(key, tile->second);
        release(tile->second);
        tiles.erase(tile);
    }
    /// Make room within mostBytes() for the tiles the view needs and does not have, before anything is
    /// listed: first what nothing asks for, the longest unseen first, then what is only foreseen, the latest
    /// needed first, then what an earlier view left, when the resident tiles stand in for it.
    void makeRoom(const std::vector<TileKey>& visible) {
        const size_t missing = size_t(std::ranges::count_if(visible, [this](const TileKey& key) {
            return !held(key) && !givenUp(key) && !onTheWay.contains(key);
        }));
        const size_t coming = (missing + onTheWay.size()) * terrainTileBytes;
        const auto fits = [&] { return coming <= mostBytes() && heldBytes() <= mostBytes() - coming; };
        if (fits()) {
            return;
        }
        std::set<TileKey> untouched(visible.begin(), visible.end());
        untouched.insert(residentKeys.begin(), residentKeys.end());
        struct Spare {
            int use;      ///< 0: none, 1: foreseen, 2: an earlier view's.
            double first; ///< The smaller goes first.
            TileKey key;
        };
        std::map<TileKey, double> needed;
        for (size_t i = 0; i < wishes.size(); i++) {
            needed.emplace(wishKeys[i], wishes[i].needed);
        }
        std::set<TileKey> earlier(lastComplete.begin(), lastComplete.end());
        earlier.insert(interims.begin(), interims.end());
        std::vector<Spare> spare;
        for (const auto& [key, tile] : tiles) {
            if (untouched.contains(key)) {
                continue;
            }
            if (const auto wish = needed.find(key); wish != needed.end()) {
                spare.push_back({1, -wish->second, key});
            } else if (!earlier.contains(key)) {
                spare.push_back({0, double(tile.lastDrawn), key});
            } else if (resident.tiles > 0 && resident.ready == resident.tiles) {
                spare.push_back({2, double(tile.lastDrawn), key});
            }
        }
        std::ranges::sort(spare, [](const Spare& a, const Spare& b) {
            return std::tie(a.use, a.first, a.key) < std::tie(b.use, b.first, b.key);
        });
        for (const Spare& s : spare) {
            if (fits()) {
                break;
            }
            drop(s.key);
        }
    }
    /// Release the least recently listed textures above the budget, never those on
    /// screen.
    void evict(const std::set<TileKey>& keep) {
        const size_t budget = policy.textureBytes + residentTextureBytes;
        if (textureBytes <= budget) {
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
            if (textureBytes <= budget - policy.textureBytes / 4) {
                break;
            }
            drop(key);
        }
    }

    /// Where the tile `key` lies in the level.
    static std::pair<WorldPoint, WorldPoint> corners(const TileKey& key, const Generation& g) {
        const double size = tileUnits(key.level), upm = g.placement.unitsPerMetre;
        const WorldPoint a{g.placement.origin.x + key.ix * size / upm,
                           g.placement.origin.y + key.iy * size / upm};
        return {a, {a.x + size / upm, a.y + size / upm}};
    }
    /// The tile an update chose as prepare() lists it; none when it is empty.
    std::optional<TerrainQuad> quad(const Listed& listed, const Generation& g) const {
        const Tile& tile = tiles.at(listed.key);
        if (!tile.geometry) {
            return std::nullopt;
        }
        const auto [a, b] = corners(listed.key, g);
        TerrainQuad quad{
            tile.geometry.get(),       tile.light.get(),  tile.material.get(), tile.shading.get(), a, b,
            g.placement.unitsPerMetre, g.placement.frontZ};
        quad.upload = tile.upload;
        quad.drawn = listed.drawn;
        quad.casts = listed.casts;
        if (!listed.part.empty()) {
            // Cut to whole cells, whose corners are those of the tiles beside it (corners()), and the same
            // part of its textures: both are exact, a tile being a power of two of cells.
            const sokrat::Cells all = cellsOf(listed.key);
            const double size = all.x1 - all.x0, upm = g.placement.unitsPerMetre;
            const auto share = [size](int cell, int from) { return float((cell - from) / size); };
            quad.part = {share(listed.part.x0, all.x0), share(listed.part.y0, all.y0),
                         share(listed.part.x1, all.x0), share(listed.part.y1, all.y0)};
            quad.topLeft = {g.placement.origin.x + listed.part.x0 * cellUnits / upm,
                            g.placement.origin.y + listed.part.y0 * cellUnits / upm};
            quad.bottomRight = {g.placement.origin.x + listed.part.x1 * cellUnits / upm,
                                g.placement.origin.y + listed.part.y1 * cellUnits / upm};
        }
        return quad;
    }
    void keepResident(const Generation& g);
    void standIn(const Generation& g, std::span<const TileKey> late);
    TerrainCoverage cover(const Generation& g, std::span<const TileKey> inView,
                          const std::array<double, 4>& seen, double cellPixels);
    void demand(const Generation& g, const Camera& camera, const Viewport& viewport, int level, int down,
                const std::array<double, 4>& seen, const std::optional<tp::ShadowRay>& sun);
    int fittingDemand(const Generation& g, const Camera& camera, const Viewport& viewport,
                      const std::array<double, 4>& seen, const std::optional<tp::ShadowRay>& sun);
    TerrainMemory memory(const std::vector<TileKey>& visible) const;
    bool plan(const Generation& g, Clock::time_point now);
    bool held(const TileKey& key) const {
        return tiles.contains(key);
    }
    bool givenUp(const TileKey& key) const {
        const auto tries = failures.find(key);
        return tries != failures.end() && tries->second >= triesPerTile;
    }
    TerrainLayerStats update(const Camera& camera, const Viewport& viewport,
                             const std::optional<tp::ShadowRay>& sun);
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

TerrainLayer::TerrainLayer(SDL_GPUDevice* device, const std::filesystem::path& assets, unsigned workers,
                           TilePainter painter)
    : impl(std::make_unique<Impl>()) {
    if (!device) {
        throw std::runtime_error("TerrainLayer needs an SDL GPU device");
    }
    impl->device = device;
    impl->store.emplace(device);
    impl->painter = painter ? std::move(painter) : TilePainter(tp::paintSurface);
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
    impl->refusedAbove = SIZE_MAX;
    impl->wake.notify_all();
}

void TerrainLayer::setPolicy(const TerrainPolicy& policy) {
    if (policy.trace && !impl->policy.trace) {
        impl->pace = TilePace();
        impl->lives.clear();
    }
    if (policy != impl->policy) {
        impl->refusedAbove = SIZE_MAX;
    }
    impl->policy = policy;
}

void TerrainLayer::refuseTexturesAbove(size_t bytes) {
    impl->store->refuseAbove(bytes);
}

void TerrainLayer::setDetail(Detail detail) {
    impl->detail = detail;
}

void TerrainLayer::setMask(std::optional<terrain::paint::MaskView> mask) {
    impl->mask = mask ? static_cast<int>(*mask) : noMask;
}

TerrainLayerStats TerrainLayer::prepare(const Camera& camera, const Viewport& viewport,
                                        const std::optional<tp::ShadowRay>& sun) {
    auto stats = impl->update(camera, viewport, sun);
    for (const auto& listed : impl->shown) {
        if (auto tile = impl->quad(listed, *impl->drawn)) {
            impl->quads.push_back(*tile);
        }
    }
    return stats;
}

std::span<const TerrainQuad> TerrainLayer::quads() const {
    return impl->quads;
}

// The tiles of the whole terrain at one coarse level (TerrainPolicy::resident): which they are, and how many
// are usable.
void TerrainLayer::Impl::keepResident(const Generation& g) {
    const size_t budget = policy.resident ? policy.residentBytes : 0;
    if (residentFor != g.id || residentMask != mask || residentBudget != budget) {
        residentFor = g.id;
        residentMask = mask;
        residentBudget = budget;
        residentKeys.clear();
        resident = {};
        const auto level = residentTileLevel(g.width, g.height, budget);
        resident.doesNotFit = policy.resident && !level;
        if (resident.doesNotFit) {
            SDL_Log("The whole terrain (%.0f x %.0f m) does not fit into %.0f MiB: places may stay empty "
                    "while the view moves fast",
                    g.width / g.placement.unitsPerMetre, g.height / g.placement.unitsPerMetre,
                    double(budget) / (1 << 20));
        } else if (policy.resident) {
            resident.level = *level;
            makeTextures();
            const double size = tileUnits(*level);
            const int columns = int(std::ceil(g.width / size)), rows = int(std::ceil(g.height / size));
            for (int iy = 0; iy < rows; iy++) {
                for (int ix = 0; ix < columns; ix++) {
                    residentKeys.push_back({g.contents(*level, ix, iy), mask, *level, ix, iy});
                }
            }
        }
    }
    resident.tiles = residentKeys.size();
    resident.ready = resident.failed = 0;
    residentTextureBytes = 0;
    for (const TileKey& key : residentKeys) {
        if (const auto found = tiles.find(key); found != tiles.end()) {
            resident.ready++;
            residentTextureBytes += found->second.bytes;
        } else if (givenUp(key)) {
            resident.failed++;
        }
    }
}

// What may stand in for the tiles `late` of a view, the best first: what shows the terrain as it is before
// what shows it as it was.
void TerrainLayer::Impl::standIn(const Generation& g, std::span<const TileKey> late) {
    stands.clear();
    const int level = late.front().level;
    sokrat::Cells place = cellsOf(late.front());
    for (const TileKey& key : late) {
        place = place.around(cellsOf(key));
    }
    const auto offer = [&](const TileKey& key, Stand::Kind kind) {
        if (tiles.contains(key) && (kind != Stand::Kind::Outdated || policy.showEarlier)) {
            stands.push_back({key, kind});
        }
    };
    for (const TileKey& key : lastComplete) {
        offer(key, g.has(key) && key.mask == mask ? Stand::Kind::Earlier : Stand::Kind::Outdated);
    }
    for (const TileKey& key : residentKeys) {
        offer(key, Stand::Kind::Resident);
    }
    // and whatever else is held there, of any resolution
    for (const auto& [key, tile] : tiles) {
        if (key.mask == mask && !cellsOf(key).meet(place).empty() && g.has(key)) {
            stands.push_back({key, Stand::Kind::Earlier});
        }
    }
    // finer ones before coarser ones, of either the nearest to the resolution wanted first
    const auto order = [level](const Stand& s) {
        const int off = s.key.level - level;
        return std::tuple(s.kind == Stand::Kind::Outdated, off < 0, std::abs(off), s.key, s.kind);
    };
    std::ranges::sort(stands, {}, order);
    const auto same = std::ranges::unique(stands, {}, &Stand::key);
    stands.erase(same.begin(), same.end());
    sources.clear();
    for (size_t i = 0; i < stands.size(); i++) {
        sources.push_back({cellsOf(stands[i].key), std::uint32_t(i)});
    }
}

// List what stands in for the tiles in view that are not ready, and measure what the view is made of.
// `seen` is the view in cells, `cellPixels` how wide a cell is on the screen.
TerrainCoverage TerrainLayer::Impl::cover(const Generation& g, std::span<const TileKey> inView,
                                          const std::array<double, 4>& seen, double cellPixels) {
    TerrainCoverage made;
    // the part of some cells in view and within the world, in square pixels
    const double worldRight = g.width / cellUnits, worldBottom = g.height / cellUnits;
    const auto pixels = [&](const sokrat::Cells& c) {
        const double w = std::min({double(c.x1), seen[2], worldRight}) -
                         std::max({double(c.x0), seen[0], 0.}),
                     h = std::min({double(c.y1), seen[3], worldBottom}) -
                         std::max({double(c.y0), seen[1], 0.});
        return w > 0 && h > 0 ? w * h * cellPixels * cellPixels : 0;
    };
    std::vector<TileKey> late;
    for (const TileKey& key : inView) {
        const double area = pixels(cellsOf(key));
        made.wanted += area;
        if (const auto found = tiles.find(key); found != tiles.end()) {
            (found->second.geometry ? made.detail : made.empty) += area;
        } else {
            late.push_back(key);
        }
    }
    made.late = late.size();
    if (late.empty()) {
        return made;
    }
    standIn(g, late);
    for (const TileKey& key : late) {
        sokrat::coverFrom(cellsOf(key), sources, covering);
        for (const sokrat::Piece& piece : covering.pieces) {
            const Stand& stand = stands[piece.id];
            const double area = pixels(piece.cells);
            (stand.kind == Stand::Kind::Earlier    ? made.earlier
             : stand.kind == Stand::Kind::Resident ? made.resident
                                                   : made.outdated) += area;
            tiles.at(stand.key).lastDrawn = frame;
            if (area > 0) {
                shown.push_back({.key = stand.key, .part = piece.cells, .drawn = true, .casts = false});
            }
        }
        for (const sokrat::Cells& rest : covering.rest) {
            made.uncovered += pixels(rest);
        }
    }
    return made;
}

// List the tiles the view needs (tileWishes): `seen` is the view in cells, `level` that of its tiles, `down`
// of them given up for want of room, `sun` how the frame's shadows are cast when not in the terrain's own
// light.
void TerrainLayer::Impl::demand(const Generation& g, const Camera& camera, const Viewport& viewport,
                                int level, int down, const std::array<double, 4>& seen,
                                const std::optional<tp::ShadowRay>& sun) {
    // the rock that casts shadows into the view: as far towards the light as the rays go (as the painter)
    const auto own = g.shading->shadowRay();
    const std::array<double, 2> ray =
        sun ? std::array{sun->step[0], sun->step[1]} : std::array{double(own[0]), double(own[1])};
    const double reach = (sun ? sun->reach : double(g.shading->shadowLimits()[2])) / cellUnits;
    TileDemand view{.view = {.edge = seen},
                    .level = level,
                    .coarser = down,
                    .pixelsPerUnit = camera.pixelsPerMeter(viewport) / g.placement.unitsPerMetre,
                    .detail = detail,
                    .world = {g.width / cellUnits, g.height / cellUnits},
                    .shadow = {ray[0] * reach, ray[1] * reach}};
    if (policy.foresee) {
        view.view.speed = speed.speed();
        view.horizon = horizonSeconds;
        view.worth = worthSeconds;
    }
    tileWishes(view, wishes);
    wishKeys.clear();
    for (const TileWish& w : wishes) {
        wishKeys.push_back({g.contents(w.level, w.ix, w.iy), mask, w.level, w.ix, w.iy});
    }
}

// List the tiles the view needs at the level it takes, or at a coarser one where those do not fit into
// mostBytes(). @return The level.
int TerrainLayer::Impl::fittingDemand(const Generation& g, const Camera& camera, const Viewport& viewport,
                                      const std::array<double, 4>& seen,
                                      const std::optional<tp::ShadowRay>& sun) {
    const int level = terrainTileLevel(camera.pixelsPerMeter(viewport) / g.placement.unitsPerMetre, detail);
    const double most = double(mostBytes());
    // a level finer than the last view's is tried again, but has to leave some room: not back and forth
    int down = std::max(0, coarser - 1);
    while (true) {
        demand(g, camera, viewport, level, down, seen, sun);
        const double need = double(std::ranges::count_if(wishes, &TileWish::now)) * double(terrainTileBytes);
        if (need <= (down < coarser ? most * (1 - roomToSpare) : most) || level - down == coarsestTileLevel) {
            break;
        }
        down++;
    }
    coarser = down;
    return level - down;
}

// What the tiles take, by what they are kept for: the view's are `visible`.
TerrainMemory TerrainLayer::Impl::memory(const std::vector<TileKey>& visible) const {
    TerrainMemory m;
    const std::set<TileKey> needed(visible.begin(), visible.end()),
        foreseen(wishKeys.begin(), wishKeys.end()), kept(residentKeys.begin(), residentKeys.end());
    std::set<TileKey> standing(lastComplete.begin(), lastComplete.end());
    standing.insert(interims.begin(), interims.end());
    for (const Listed& listed : shown) {
        standing.insert(listed.key);
    }
    for (const auto& [key, tile] : tiles) {
        (kept.contains(key)       ? m.resident
         : needed.contains(key)   ? m.needed
         : foreseen.contains(key) ? m.ahead
         : standing.contains(key) ? m.standing
                                  : m.unused) += tile.bytes;
    }
    m.free = store->freeBytes();
    m.staging = store->stagingBytes();
    return m;
}

// Decide what the workers paint next, in which order: what stands in for everything else, then what the view
// needs, by when it needs it. @return Whether there is something to paint.
bool TerrainLayer::Impl::plan(const Generation& g, Clock::time_point now) {
    std::map<TileKey, Clock::time_point> busy;
    {
        std::lock_guard lock(mutex);
        busy = painting;
    }
    freeIn.assign(workers.size(), 0);
    size_t worker = 0;
    for (const auto& [key, since] : busy) {
        if (since != Clock::time_point{} && worker < freeIn.size()) {
            const double spent = std::chrono::duration<double>(now - since).count();
            freeIn[worker++] = std::max(0., paintTime(key.level) - spent);
        }
    }
    const auto wantedYet = [&](const TileKey& key) {
        return !held(key) && !busy.contains(key) && !givenUp(key);
    };
    jobs.clear();
    jobKeys.clear();
    jobNow.clear();
    const auto ask = [&](const TileKey& key, sokrat::Job job) {
        job.cost = paintTime(key.level);
        job.id = std::uint32_t(jobKeys.size());
        jobs.push_back(job);
        jobKeys.push_back(key);
    };
    // Tiles of the future take at most half the textures: those held already count.
    size_t room = policy.textureBytes / 2 / terrainTileBytes;
    for (size_t i = 0; i < wishes.size(); i++) {
        const TileWish& w = wishes[i];
        if (wantedYet(wishKeys[i])) {
            ask(wishKeys[i], {.use = w.use, .needed = w.needed, .until = w.until, .tie = w.tie});
            jobNow.push_back(w.now);
        } else if (!w.now && w.use != sokrat::Use::Around && room > 0) {
            room--;
        }
    }
    const size_t asked = jobs.size();
    for (const TileKey& key : residentKeys) {
        if (wantedYet(key)) {
            ask(key, {.use = sokrat::Use::Base, .until = std::numeric_limits<double>::infinity()});
        }
    }
    sokrat::planWork(jobs, freeIn, workPlan);

    interims.clear();
    if (policy.interim) {
        // What will be late gets a coarser tile first: one of them holds the places of many.
        lateness.assign(asked, std::numeric_limits<double>::infinity()); // of those left out
        for (const sokrat::Planned& p : workPlan.order) {
            if (p.id < asked) {
                lateness[p.id] = p.lateness();
            }
        }
        std::map<TileKey, sokrat::Job> first;
        for (size_t i = 0; i < asked; i++) {
            const TileKey key = jobKeys[i];
            const int level = std::max(key.level - interimLevels, coarsestTileLevel);
            if (jobs[i].use != sokrat::Use::View || lateness[i] < interimLateness * jobs[i].cost ||
                (resident.tiles > 0 && level <= resident.level)) {
                continue;
            }
            const int n = key.level - level, ix = key.ix >> n, iy = key.iy >> n;
            auto& job =
                first
                    .try_emplace({g.contents(level, ix, iy), mask, level, ix, iy},
                                 sokrat::Job{.needed = jobs[i].needed, .until = jobs[i].until, .tie = -1})
                    .first->second;
            job.needed = std::min(job.needed, jobs[i].needed);
            job.until = std::max(job.until, jobs[i].until);
        }
        for (const auto& [key, job] : first) {
            interims.push_back(key);
            if (wantedYet(key)) {
                ask(key, job);
            }
        }
        if (jobKeys.size() > asked) {
            sokrat::planWork(jobs, freeIn, workPlan);
        }
    }

    // Every tile has its place before it is painted: what is held and what is on its way leave so much.
    const size_t taken = heldBytes() + onTheWay.size() * terrainTileBytes;
    size_t space = mostBytes() > taken ? (mostBytes() - taken) / terrainTileBytes : 0;
    std::erase_if(workPlan.order, [&](const sokrat::Planned& p) {
        const bool future = p.id < asked && !jobNow[p.id];
        const bool counts = jobs[p.id].use != sokrat::Use::Base;
        if ((future && room == 0) || (counts && space == 0)) {
            return true;
        }
        room -= future;
        space -= counts;
        return false;
    });
    std::lock_guard lock(mutex);
    wanted.clear();
    for (const sokrat::Planned& p : workPlan.order) {
        if (!painting.contains(jobKeys[p.id])) { // a worker may have taken it meanwhile
            wanted.push_back(jobKeys[p.id]);
        }
    }
    if (policy.trace) {
        noteRequests(now);
    }
    return !wanted.empty();
}

// Paint and upload what the view needs, and choose the tiles to show.
TerrainLayerStats TerrainLayer::Impl::update(const Camera& camera, const Viewport& viewport,
                                             const std::optional<tp::ShadowRay>& sun) {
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
        m.onTheWay.clear();
        for (const auto& [key, since] : m.painting) {
            m.onTheWay.insert(key);
        }
        stats.memory.surfaces = (m.painting.size() + m.spareSurfaces.size()) * terrainTileBytes;
    }
    std::vector<TileKey> visible; // what this frame's picture takes: in view, or casting into it
    std::vector<TileKey> inView;  // those of `visible` on the screen itself
    std::vector<TileKey> ahead;   // others of the same level, for the depth of the shadows beside the view
    std::array<double, 4> seenCells{}; // the view in cells (cellsOf): left, top, right, bottom
    double cellPixels = 0;             // how wide a cell is on the screen
    if (g) {
        m.keepResident(*g);
        const double upm = g->placement.unitsPerMetre;
        const WorldPoint a = camera.unproject({0, 0}, viewport);
        const WorldPoint b = camera.unproject(
            {static_cast<double>(viewport.pixelWidth), static_cast<double>(viewport.pixelHeight)}, viewport);
        const auto cellAt = [&](double metres, double origin) { return (metres - origin) * upm / cellUnits; };
        seenCells = {cellAt(a.x, g->placement.origin.x), cellAt(a.y, g->placement.origin.y),
                     cellAt(b.x, g->placement.origin.x), cellAt(b.y, g->placement.origin.y)};
        cellPixels = cellUnits / upm * camera.pixelsPerMeter(viewport);
        m.speed.follow(seenCells,
                       m.lastUpdate ? std::chrono::duration<double>(start - *m.lastUpdate).count() : 0);
        const int level = m.fittingDemand(*g, camera, viewport, seenCells, sun);
        stats.pixelsPerUnit = tilePixelsPerUnit(level);
        stats.coarser = size_t(m.coarser);
        for (size_t i = 0; i < m.wishes.size(); i++) {
            const TileWish& w = m.wishes[i];
            if (w.now) {
                visible.push_back(m.wishKeys[i]);
                if (w.use == sokrat::Use::View && w.needed <= 0) {
                    inView.push_back(m.wishKeys[i]);
                }
            } else if (w.level == level) {
                ahead.push_back(m.wishKeys[i]);
            }
        }
        if (m.policy.trace) {
            for (const TileKey& key : inView) {
                m.noteSeen(key, start);
            }
        }
        m.makeRoom(visible);
        if (m.plan(*g, start)) {
            m.wake.notify_all();
        }
    } else {
        std::lock_guard lock(m.mutex);
        m.wanted.clear();
        m.wishes.clear();
        m.wishKeys.clear();
        m.interims.clear();
    }
    m.lastUpdate = start;
    const auto missing = std::ranges::count_if(visible, [&](const TileKey& key) { return !m.held(key); });

    m.drawn = g;
    const auto show = [&](const TileKey& key) {
        if (const auto found = m.tiles.find(key); found != m.tiles.end()) {
            found->second.lastDrawn = m.frame;
            m.shown.push_back({key});
        }
    };
    if (g) {
        std::ranges::for_each(visible, show);
        std::ranges::for_each(ahead, show); // out of view: for the depth of the shadows cast into it
        stats.coverage = m.cover(*g, inView, seenCells, cellPixels);
    }
    if (missing > 0 && g) {
        // Of the last complete picture, only what lies where this one looks or takes its shadows from is of
        // use any more: it keeps casting its shadows until the new tiles do.
        sokrat::Cells place = cellsOf(visible.front());
        for (const TileKey& key : visible) {
            place = place.around(cellsOf(key));
        }
        std::erase_if(m.lastComplete, [&](const TileKey& key) { return cellsOf(key).meet(place).empty(); });
        const std::set<TileKey> listed(visible.begin(), visible.end());
        for (const TileKey& key : m.lastComplete) {
            if (const auto found = m.tiles.find(key);
                found != m.tiles.end() && !listed.contains(key) && (m.policy.showEarlier || g->has(key))) {
                found->second.lastDrawn = m.frame;
                m.shown.push_back({.key = key, .part = {}, .drawn = false});
            }
        }
    }
    std::set<TileKey> keep(m.wishKeys.begin(), m.wishKeys.end());
    keep.insert(m.interims.begin(), m.interims.end());
    if (missing == 0 && g) {
        m.lastComplete = visible;
        std::erase_if(m.tiles, [&](auto& entry) { // what was replaced is no longer needed
            const bool stale = !g->has(entry.first);
            if (stale) {
                m.noteReleased(entry.first, entry.second);
                m.release(entry.second);
            }
            return stale;
        });
        std::erase_if(m.failures, [&](const auto& entry) { return !g->has(entry.first); });
    }
    keep.insert(m.lastComplete.begin(), m.lastComplete.end());
    if (g) {
        keep.insert(m.residentKeys.begin(), m.residentKeys.end());
    }
    for (const Listed& listed : m.shown) {
        keep.insert(listed.key); // also what stands in, whatever view it was painted for
    }
    m.evict(keep);
    const size_t used = m.heldBytes(), most = m.mostBytes();
    m.store->keepFree(
        std::min(std::max(freeTextureBytes, m.policy.textureBytes - std::min(m.policy.textureBytes, used)),
                 most - std::min(most, used)));
    // Complete once the terrain of the last show() is prepared and fully painted, or, after show(null),
    // once the previous terrain is gone.
    const bool settled = m.shownEmpty ? !g : (g && g->id == m.shownId);
    m.wasComplete = settled && missing == 0;

    stats.visible = visible.size();
    stats.missing = size_t(missing);
    stats.textures = m.tiles.size();
    stats.textureBytes = m.textureBytes + m.store->freeBytes();
    if (m.policy.trace) {
        const size_t surfaces = stats.memory.surfaces;
        stats.memory = m.memory(visible);
        stats.memory.surfaces = surfaces;
    }
    stats.prepareMs = millisecondsSince(start);
    return stats;
}

bool TerrainLayer::complete() const {
    return impl->wasComplete;
}

bool TerrainLayer::covered() const {
    const auto& m = *impl;
    return m.drawn && m.drawn->id == m.shownId && m.resident.tiles > 0 &&
           m.resident.ready == m.resident.tiles;
}

TerrainResident TerrainLayer::resident() const {
    return impl->resident;
}

const TilePace& TerrainLayer::pace() const {
    return impl->pace;
}
} // namespace prkos::paint
