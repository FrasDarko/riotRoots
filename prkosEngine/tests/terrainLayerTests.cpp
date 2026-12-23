// What TerrainLayer lists and reports while tiles are late: a painter that holds chosen tiles back until it
// is told, or fails them, stands for a slow or broken one, so that nothing here depends on how fast the
// machine is. A late tile in view with nothing in its place is reported as a hole, of exactly its part of the
// view; with the resident tiles it is a late tile and no hole, its place is listed once, cut from the
// resident tile that holds it. A tile without rock is empty only once it is painted; one that only casts
// shadows into the view is neither late nor a hole; tiles of an earlier terrain never stand in where the
// policy says so; a tile that fails is given up after a few tries and never counts as empty; what stands in
// is not released by the same update that lists it, however little room there is. Within a hard limit a view
// that needs more takes coarser tiles and stays covered, the same way there and back leaves the same memory,
// a GPU that refuses textures leaves a covered picture and room for others, and terrains changed while tiles
// are painted leave nothing behind. Where the view may go next is painted before it goes there, once, and
// only with what the view itself leaves.
//
//     terrain_layer_tests <staged assets>
//
// It needs an SDL GPU device (no window) and exits with 77, skipped, without one.
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/scene.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"
#include "prkos/render/terrainLayer.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>

using namespace prkos;
using namespace prkos::paint;
namespace tp = prkos::terrain::paint;

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

/// A painter whose tiles at one resolution can be held back or made to fail. It paints no rock but a plain
/// surface: full everywhere, or without any right of `rockUntil` (units).
class Painter {
public:
    void hold(double pixelsPerUnit) {
        std::lock_guard lock(mutex);
        held = pixelsPerUnit;
    }
    void release() {
        {
            std::lock_guard lock(mutex);
            held = 0;
        }
        wake.notify_all();
    }
    /// Count the tiles painted from now on.
    void countAnew() {
        std::lock_guard lock(mutex);
        places.clear();
    }
    /// How many tiles were painted more than once.
    size_t repeated() {
        std::lock_guard lock(mutex);
        return size_t(std::ranges::count_if(places, [](const auto& p) { return p.second > 1; }));
    }
    void fail(double pixelsPerUnit) {
        std::lock_guard lock(mutex);
        failing = pixelsPerUnit;
    }
    double rockUntil = 1e9;
    std::atomic<int> tries{0};   ///< How many failing tiles were tried.
    std::atomic<int> waiting{0}; ///< How many workers are held back now.

    TilePainter painter() {
        return [this](const tp::PreparedScene&, const tp::TileRequest& request, tp::PaintContext&,
                      tp::Surface& out) {
            {
                std::unique_lock lock(mutex);
                if (request.pixelsPerUnit == failing) {
                    ++tries;
                    throw std::runtime_error("this tile fails, as the test asked");
                }
                ++waiting;
                wake.wait(lock, [&] { return request.pixelsPerUnit != held; });
                --waiting;
                places[{request.pixelsPerUnit, request.worldX, request.worldY}]++;
            }
            const int n = terrainTilePixels;
            out.width = out.height = n;
            const size_t pixels = size_t(n) * n;
            out.geometry.assign(pixels * 4, 32768);
            out.light.assign(pixels * 4, request.worldX < rockUntil ? 255 : 0);
            out.material.assign(pixels * 4, 128);
        };
    }

private:
    std::mutex mutex;
    std::condition_variable wake;
    double held = 0, failing = 0;
    std::map<std::array<double, 3>, int>
        places; ///< How often the tile of a resolution and place was painted.
};
/// Lets a painter go when a check fails: the layer waits for its workers as it is destroyed. Declared after
/// the layer, so that it goes first.
struct Released {
    Painter& painter;
    ~Released() {
        painter.release();
    }
};

/// A view of `widthM` metres across and as many down, 512 pixels square, centred on `centre`.
struct View {
    Viewport viewport{512, 512, 512, 512};
    Camera camera;
    View(WorldPoint centre, double widthM) : camera{centre, 1} {
        camera.zoom = 512 / widthM / camera.pixelsPerMeter(viewport);
    }
};
/// Prepare the view until `done` (or fail after 20 s).
template <class Done>
TerrainLayerStats until(TerrainLayer& layer, const View& view, const std::string& what, Done done,
                        std::span<const TerrainInterest> elsewhere = {}) {
    const auto start = SDL_GetTicks();
    while (true) {
        const auto stats = layer.prepare(view.camera, view.viewport, {}, elsewhere);
        if (done(stats)) {
            return stats;
        }
        require(SDL_GetTicks() - start < 20000, "Waited too long for " + what);
        SDL_Delay(2);
    }
}
constexpr double viewPixels = 512. * 512.;
bool near(double a, double b) {
    return std::abs(a - b) < 1; // square pixels
}
/// What a view was made of, for the message of a check that fails.
std::string told(const TerrainCoverage& c) {
    const auto part = [](const char* name, double v) {
        return std::string(name) + std::to_string(std::lround(v));
    };
    return part(" [wanted ", c.wanted) + part(", detail ", c.detail) + part(", empty ", c.empty) +
           part(", earlier ", c.earlier) + part(", outdated ", c.outdated) + part(", resident ", c.resident) +
           part(", uncovered ", c.uncovered) + part(", late ", double(c.late)) + "]";
}
void addsUp(const TerrainCoverage& c) {
    require(near(c.detail + c.empty + c.earlier + c.outdated + c.resident + c.uncovered, c.wanted),
            "The parts of the coverage do not add up to what was wanted" + told(c));
}
/// The square pixels of the view the drawn tiles cover, none of them overlapping another.
double drawnPixels(const TerrainLayer& layer, const View& view) {
    struct Box {
        double x0, y0, x1, y1;
    };
    std::vector<Box> boxes;
    double sum = 0;
    for (const TerrainQuad& quad : layer.quads()) {
        if (!quad.drawn) {
            continue;
        }
        const auto a = view.camera.project(quad.topLeft, view.viewport),
                   b = view.camera.project(quad.bottomRight, view.viewport);
        const Box box{std::max(a.x, 0.), std::max(a.y, 0.), std::min(b.x, 512.), std::min(b.y, 512.)};
        if (box.x1 <= box.x0 || box.y1 <= box.y0) {
            continue;
        }
        for (const Box& other : boxes) {
            const double w = std::min(box.x1, other.x1) - std::max(box.x0, other.x0),
                         h = std::min(box.y1, other.y1) - std::max(box.y0, other.y0);
            require(w < 1e-6 || h < 1e-6, "Two drawn tiles overlap");
        }
        boxes.push_back(box);
        sum += (box.x1 - box.x0) * (box.y1 - box.y0);
    }
    return sum;
}

void run(SDL_GPUDevice* device, const std::string& assets) {
    // 96 x 64 m of rock, 24 units to a metre (what the painter above makes of it needs no more)
    const double upm = 24;
    const auto scene = [&] {
        terrain::Description empty; // only the world counts: the painter above paints the rock
        empty.world = {.width = 96 * upm, .height = 64 * upm, .ground = 64 * upm};
        return std::make_shared<const terrain::scene::Scene>(terrain::scene::build(empty));
    };
    const TerrainPlacement placement{.origin = {-10, -20}, .unitsPerMetre = upm};
    const double widthM = 5;
    const View close({20, 10}, widthM);
    // the resolution of the tiles such a view takes: those that are held back
    const double fine =
        tilePixelsPerUnit(terrainTileLevel(close.camera.pixelsPerMeter(close.viewport) / upm, Detail::Full));

    { // a hole, and what stands in for it
        Painter painter;
        painter.hold(fine);
        TerrainLayer layer(device, assets, 2, painter.painter());
        const Released released{painter};
        layer.show(scene(), placement);
        auto stats = until(layer, close, "the tiles to be asked for",
                           [](const auto& s) { return s.coverage.late > 0; });
        addsUp(stats.coverage);
        require(near(stats.coverage.wanted, viewPixels) && near(stats.coverage.uncovered, viewPixels),
                "With nothing painted the whole view is a hole");
        require(layer.quads().empty() && !layer.covered() && !layer.complete(), "Nothing is listed yet");

        layer.setPolicy({.resident = true, .trace = true});
        // both workers hold a fine tile: the resident ones wait for them
        painter.release();
        until(layer, close, "the resident tiles", [&](const auto&) { return layer.covered(); });
        const auto resident = layer.resident();
        require(resident.level == -2 && resident.tiles == 6 && resident.ready == 6 && !resident.doesNotFit,
                "96 x 64 m take 3 x 2 resident tiles of 42.7 m");
        stats = until(layer, close, "the view", [&](const auto&) { return layer.complete(); });
        addsUp(stats.coverage);
        require(near(stats.coverage.detail, viewPixels) && stats.coverage.late == 0, "The view is complete");
        require(near(drawnPixels(layer, close), viewPixels), "The tiles cover the view");

        // somewhere else, with the fine tiles held back: late, and no hole
        painter.hold(fine);
        const View away({60, 20}, widthM);
        stats = layer.prepare(away.camera, away.viewport);
        addsUp(stats.coverage);
        require(stats.coverage.late > 0 && near(stats.coverage.resident, viewPixels) &&
                    stats.coverage.uncovered == 0,
                "The resident tiles stand in for all of a view whose tiles are late" + told(stats.coverage));
        require(near(drawnPixels(layer, away), viewPixels), "What stands in covers the view once");
        for (const TerrainQuad& quad : layer.quads()) {
            const bool whole = quad.part == std::array<float, 4>{0, 0, 1, 1};
            require(whole != !quad.casts, "What stands in is cut to its place and casts no shadow");
            // the part of the texture is where the place lies in the resident tile, 256 / 6 m wide
            if (!whole) {
                const double size = terrainTilePixels / (tilePixelsPerUnit(-2) * upm);
                const double tile = std::floor((quad.topLeft.x - placement.origin.x) / size + 1e-9);
                require(std::abs(quad.part[0] - ((quad.topLeft.x - placement.origin.x) / size - tile)) < 1e-6,
                        "The part of the texture is not where the tile lies");
            }
        }
        // part of the way: one column of the view is still held, the others are there
        // (how far the first view painted ahead depends on where the light comes from: on until one is late)
        double x = 20;
        do {
            x += 256 / fine / upm;
            stats = layer.prepare(View({x, 10}, widthM).camera, close.viewport);
        } while (stats.coverage.late == 0 && x < 60);
        const View between({x, 10}, widthM);
        addsUp(stats.coverage);
        require(stats.coverage.detail > 0 && stats.coverage.resident > 0 && stats.coverage.uncovered == 0 &&
                    near(drawnPixels(layer, between), viewPixels),
                "Ready tiles stay, and only the late ones are stood in for" + told(stats.coverage));
        painter.release();
        until(layer, between, "the view", [&](const auto&) { return layer.complete(); });
        const auto& pace = layer.pace();
        require(pace.finished > 0 && pace.ready.count() == pace.finished && pace.spare.percentile(0) < 0,
                "The trace has the tiles, and those that were late");
        std::cout << "trace: " << pace.finished << " finished, " << pace.cancelled << " cancelled, "
                  << pace.seenAgain << " seen again\n";
        // another terrain: nothing of the first one stands in, whatever was held from it
        painter.hold(fine);
        layer.setPolicy({.resident = true, .showEarlier = false});
        layer.show(scene(), placement);
        stats = until(layer, between, "the new terrain", [&](const auto&) { return layer.covered(); });
        stats = layer.prepare(between.camera, between.viewport);
        addsUp(stats.coverage);
        require(stats.coverage.outdated == 0 && stats.coverage.earlier == 0 &&
                    near(stats.coverage.resident, viewPixels),
                "Tiles of another terrain stand in" + told(stats.coverage));
        painter.release();
    }
    { // the same without resident tiles: what an editor shows while it paints again
        Painter painter;
        TerrainLayer layer(device, assets, 2, painter.painter());
        const Released released{painter};
        layer.show(scene(), placement);
        until(layer, close, "the view", [&](const auto&) { return layer.complete(); });
        painter.hold(fine);
        layer.show(scene(), placement);
        auto stats =
            until(layer, close, "the new terrain", [](const auto& s) { return s.coverage.late > 0; });
        addsUp(stats.coverage);
        require(near(stats.coverage.outdated, viewPixels), "An editor keeps showing the terrain as it was");
        layer.setPolicy({.showEarlier = false});
        stats = layer.prepare(close.camera, close.viewport);
        require(near(stats.coverage.uncovered, viewPixels), "A revision that is not asked for is a hole");
        painter.release();
    }
    { // what stands in from an earlier view is kept while it does, whatever the budget
        Painter painter;
        TerrainLayer layer(device, assets, 2, painter.painter());
        const Released released{painter};
        layer.show(scene(), placement);
        const View here({10, 0}, 20), there({70, 25}, 20), closer({10, 0}, widthM);
        until(layer, here, "a wide view", [&](const auto&) { return layer.complete(); });
        until(layer, there, "another one", [&](const auto&) { return layer.complete(); });
        painter.hold(fine);
        layer.setPolicy({.textureBytes = terrainTileBytes});
        const auto stats = layer.prepare(closer.camera, closer.viewport);
        addsUp(stats.coverage);
        require(near(stats.coverage.earlier, viewPixels) && near(drawnPixels(layer, closer), viewPixels),
                "The wide view's tiles stand in for the close one" + told(stats.coverage));
        painter.release();
    }
    { // empty is what was painted and found empty; the world ends where it ends
        Painter painter;
        painter.rockUntil = 30 * upm; // 20 m in the level
        TerrainLayer layer(device, assets, 2, painter.painter());
        const Released released{painter};
        layer.show(scene(), placement);
        auto stats = until(layer, close, "the view", [&](const auto&) { return layer.complete(); });
        addsUp(stats.coverage);
        require(stats.coverage.empty > 0 && stats.coverage.detail > 0 && stats.coverage.uncovered == 0,
                "Tiles without rock are known to be empty");
        const View edge({-10, 10}, widthM); // the left half lies beyond the world
        stats = until(layer, edge, "the edge", [&](const auto&) { return layer.complete(); });
        require(near(stats.coverage.wanted, viewPixels / 2), "Beyond the world nothing is wanted");
    }
    { // tiles that fail are given up, stay late, and are not empty
        Painter painter;
        painter.fail(fine);
        TerrainLayer layer(device, assets, 2, painter.painter());
        const Released released{painter};
        layer.setPolicy({.resident = true, .trace = true});
        layer.show(scene(), placement);
        auto stats = until(layer, close, "the failing tiles", [&](const auto& s) {
            return layer.covered() && s.missing > 0 && layer.pace().failed >= 3 * s.missing;
        });
        const int tried = painter.tries;
        for (int i = 0; i < 20; i++) {
            stats = layer.prepare(close.camera, close.viewport);
            SDL_Delay(2);
        }
        require(stats.coverage.empty == 0 && near(stats.coverage.resident, viewPixels) && !layer.complete(),
                "A tile that failed counts as ready or empty");
        require(painter.tries <= tried + 3 * 40, "A failing tile is tried again and again");
    }
    { // the rock that casts shadows lies where the frame's light comes from, not where the terrain's own does
        Painter painter;
        TerrainLayer layer(device, assets, 4, painter.painter());
        const Released released{painter};
        layer.show(scene(), placement);
        const double cos = std::cos(.5), sin = std::sin(.5), reachM = 200 / upm;
        for (const auto& [x, y] : {std::array{-cos, -sin}, std::array{cos, -sin}, std::array{0., -1.}}) {
            const tp::ShadowRay ray{.step = {x, y, .4}, .bias = 1, .reach = 200};
            const auto start = SDL_GetTicks();
            do {
                layer.prepare(close.camera, close.viewport, ray);
                require(SDL_GetTicks() - start < 20000, "Waited too long for what casts shadows");
                SDL_Delay(2);
            } while (!layer.complete());
            // every ray that starts in the view passes over painted rock all the way
            for (double v = 0; v <= 1; v += .125) {
                for (double u = 0; u <= 1; u += .125) {
                    for (double t = 0; t < 1; t += .02) {
                        const WorldPoint at{20 + widthM * (u - .5) + x * reachM * t,
                                            10 + widthM * (v - .5) + y * reachM * t};
                        constexpr double seam = 1e-9; // two tiles meet there, to the last bits
                        require(std::ranges::any_of(layer.quads(),
                                                    [&](const TerrainQuad& q) {
                                                        return q.casts && at.x >= q.topLeft.x - seam &&
                                                               at.x <= q.bottomRight.x + seam &&
                                                               at.y >= q.topLeft.y - seam &&
                                                               at.y <= q.bottomRight.y + seam;
                                                    }),
                                "A ray towards the light leaves the painted rock at " + std::to_string(at.x) +
                                    ", " + std::to_string(at.y));
                    }
                }
            }
        }
    }
    // what a view needs without a limit, and the same with one
    const auto besidesResident = [](const TerrainMemory& m) { return m.textures() - m.resident; };
    size_t needs = 0, around = 0;
    {
        Painter painter;
        TerrainLayer layer(device, assets, 4, painter.painter());
        const Released released{painter};
        layer.setPolicy({.resident = true, .trace = true});
        layer.show(scene(), placement);
        const auto stats = until(layer, close, "the view", [&](const auto&) { return layer.complete(); });
        needs = stats.visible;
        require(stats.coarser == 0 && stats.memory.needed == needs * terrainTileBytes &&
                    stats.memory.resident == layer.resident().tiles * terrainTileBytes &&
                    stats.memory.textures() == stats.textureBytes,
                "The record of the memory does not add up");
        around = until(layer, close, "what lies round the view",
                       [&](const auto&) { return layer.pace().open == 0; })
                     .memory.ahead /
                 terrainTileBytes;
    }
    { // a hard limit
        Painter painter;
        TerrainLayer layer(device, assets, 4, painter.painter());
        const Released released{painter};
        TerrainPolicy policy{.resident = true,
                             .textureBytes = 4 * terrainTileBytes,
                             .mostBytes = needs / 2 * terrainTileBytes,
                             .trace = true};
        layer.setPolicy(policy);
        layer.show(scene(), placement);
        bool within = true;
        const auto keepsTo = [&](const auto& s) {
            within = within && besidesResident(s.memory) <= policy.mostBytes;
            return layer.complete();
        };
        auto stats = until(layer, close, "a view with half the room", keepsTo);
        addsUp(stats.coverage);
        require(stats.coarser > 0 && near(stats.coverage.detail, viewPixels),
                "A view that does not fit does not take coarser tiles");
        // room for little more than the view: there and back, again and again
        policy.mostBytes = (needs + needs / 4 + 1) * terrainTileBytes;
        layer.setPolicy(policy);
        stats = until(layer, close, "a view that fits", keepsTo);
        require(stats.coarser == 0, "Finer tiles are not taken again once there is room");
        std::vector<size_t> after;
        for (int way = 0; way < 5; way++) {
            for (int step = 0; step <= 60; step++) {
                const double x = 20 + (step <= 30 ? step : 60 - step);
                stats = layer.prepare(View({x, 10}, widthM).camera, close.viewport);
                keepsTo(stats);
                require(layer.resident().ready < layer.resident().tiles || stats.coverage.uncovered == 0,
                        "A moving view with little room has a hole" + told(stats.coverage));
                SDL_Delay(1);
            }
            stats = until(layer, close, "the way back", keepsTo);
            after.push_back(stats.memory.needed + stats.memory.resident);
        }
        require(within, "The tiles take more than the hard limit");
        require(std::ranges::count(after, after.front()) == std::ptrdiff_t(after.size()) &&
                    stats.coarser == 0,
                "The same way leaves other tiles every time");
    }
    { // a GPU that has no room for what the view needs
        Painter painter;
        TerrainLayer layer(device, assets, 4, painter.painter());
        const Released released{painter};
        layer.refuseTexturesAbove((6 + needs / 2) * terrainTileBytes);
        layer.setPolicy({.resident = true, .trace = true});
        layer.show(scene(), placement);
        auto stats =
            until(layer, close, "what there is room for", [&](const auto&) { return layer.complete(); });
        require(stats.coarser > 0 && layer.covered() && stats.coverage.uncovered == 0,
                "A view without room on the GPU is not covered by coarser tiles" + told(stats.coverage));
        const size_t failed = layer.pace().failed;
        for (int i = 0; i < 50; i++) {
            stats = layer.prepare(close.camera, close.viewport);
            SDL_Delay(1);
        }
        require(layer.pace().failed == failed, "What the GPU has no room for is tried again and again");
        layer.refuseTexturesAbove(SIZE_MAX);
        layer.show(scene(), placement); // another level: the room is measured anew
        stats =
            until(layer, close, "the view with room again", [&](const auto&) { return layer.complete(); });
        require(stats.coarser == 0, "A limit of an earlier terrain is kept");
    }
    { // textures made while the terrain loads, for all that is ever held
        Painter painter;
        TerrainLayer layer(device, assets, 4, painter.painter());
        const Released released{painter};
        TerrainPolicy policy{.resident = true,
                             .textureBytes = 4 * terrainTileBytes,
                             .keptBytes = 3 * needs * terrainTileBytes,
                             .mostBytes = 3 * needs * terrainTileBytes,
                             .trace = true};
        // there and back, again and again: @return how many textures were made after the first picture
        const auto madeOnTheWay = [&] {
            layer.setPolicy(policy);
            layer.show(scene(), placement);
            until(layer, close, "the first picture", [&](const auto&) {
                return layer.complete() && layer.resident().ready == layer.resident().tiles;
            });
            const size_t first = layer.prepare(close.camera, close.viewport).texturesMade;
            size_t last = first;
            for (int way = 0; way < 4; way++) {
                const View there({way % 2 == 0 ? 70. : 20., 10}, widthM);
                last = until(layer, there, "the other end", [&](const auto& s) {
                           require(besidesResident(s.memory) <= policy.mostBytes,
                                   "The kept textures take more than the hard limit");
                           return layer.complete();
                       }).texturesMade;
            }
            return last - first;
        };
        require(madeOnTheWay() == 0, "A texture is made in play though as many are kept as may be held");
        // room for little more than a view: every way there displaces many tiles at once
        policy.keptBytes = policy.mostBytes = (needs + needs / 4 + 1) * terrainTileBytes;
        layer.show(nullptr, placement);
        require(madeOnTheWay() == 0, "Textures of tiles displaced together are released and made again");
        policy.keptBytes = 0;
        layer.show(nullptr, placement);
        require(madeOnTheWay() > 0, "The count of textures made in play says nothing");
    }
    { // so little room that not even the coarsest tiles fit, after a view that had to take coarser ones
        Painter painter;
        TerrainLayer layer(device, assets, 4, painter.painter());
        const Released released{painter};
        layer.setPolicy({.resident = true,
                         .residentBytes = size_t{1} << 20,
                         .textureBytes = terrainTileBytes,
                         .mostBytes = terrainTileBytes,
                         .trace = true});
        layer.show(scene(), placement);
        auto stats = until(layer, close, "the terrain", [](const auto& s) { return s.visible > 0; });
        require(stats.coarser > 2,
                "The view takes tiles only " + std::to_string(stats.coarser) + " levels coarser");
        const View all({38, 12}, 150);
        for (int i = 0; i < 3; i++) { // (it takes the coarsest there are, and comes to an end)
            stats = layer.prepare(all.camera, all.viewport);
            require(stats.pixelsPerUnit >= tilePixelsPerUnit(coarsestTileLevel),
                    "A view takes tiles coarser than there are");
        }
    }
    { // a hard limit and no resident tiles: what an earlier view left gives way bit by bit
        Painter painter;
        TerrainLayer layer(device, assets, 4, painter.painter());
        const Released released{painter};
        TerrainPolicy policy{.textureBytes = 4 * terrainTileBytes,
                             .mostBytes = (needs + needs / 4 + 1) * terrainTileBytes,
                             .trace = true};
        layer.setPolicy(policy);
        layer.show(scene(), placement);
        until(layer, close, "the first view", [&](const auto&) { return layer.complete(); });
        // (the old view lies within the new one, whose tiles are others, and both do not fit)
        const View wider({20, 10}, 2 * widthM);
        bool within = true;
        const auto stats = until(layer, wider, "a wider view with the old one in it", [&](const auto& s) {
            within = within && s.memory.textures() - s.memory.free <= policy.mostBytes;
            return layer.complete();
        });
        require(within && stats.coarser == 0 && near(stats.coverage.detail, viewPixels),
                "A wider view takes more than the hard limit, or not its own tiles");
    }
    { // a view at the resolution of the resident tiles: they are its own
        Painter painter;
        TerrainLayer layer(device, assets, 8, painter.painter());
        const Released released{painter};
        layer.setPolicy({.resident = true, .trace = true});
        layer.show(scene(), placement);
        const View all({38, 12}, 512 / (tilePixelsPerUnit(-2) * upm));
        until(layer, all, "the whole terrain",
              [&](const auto&) { return layer.complete() && layer.pace().open == 0; });
        require(layer.resident().level == -2 && painter.repeated() == 0,
                "A tile that is the view's and resident is painted twice");
    }
    { // textures made ahead where the whole terrain does not fit, and where the GPU refuses them
        Painter painter;
        TerrainLayer layer(device, assets, 4, painter.painter());
        const Released released{painter};
        const size_t most = 3 * needs * terrainTileBytes;
        layer.setPolicy({.resident = true,
                         .residentBytes = 1,
                         .textureBytes = 4 * terrainTileBytes,
                         .keptBytes = most,
                         .mostBytes = most});
        layer.show(scene(), placement);
        require(
            until(layer, close, "the terrain", [](const auto& s) { return s.visible > 0; }).textureBytes >=
                    most &&
                layer.resident().doesNotFit,
            "No textures are made ahead for a terrain that does not fit as a whole");
        TerrainLayer poor(device, assets, 4, painter.painter());
        poor.refuseTexturesAbove(most / 2);
        poor.setPolicy({.resident = true, .keptBytes = most, .mostBytes = most});
        poor.show(scene(), placement);
        const size_t left =
            until(poor, close, "the terrain", [](const auto& s) { return s.visible > 0; }).textureBytes;
        require(left > 0 && left <= most / 4 + terrainTileBytes,
                "A GPU that refuses textures is left without room for anything else");
    }
    { // where the view may go next
        Painter painter;
        TerrainLayer layer(device, assets, 4, painter.painter());
        const Released released{painter};
        // (a budget for the view alone: what is kept elsewhere comes on top of it)
        TerrainPolicy policy{.resident = true, .textureBytes = needs * terrainTileBytes, .trace = true};
        layer.setPolicy(policy);
        layer.show(scene(), placement);
        const View other({70, 20}, widthM);
        const std::array there{TerrainInterest{other.camera}}, back{TerrainInterest{close.camera}};
        const auto ready = [&](const auto& s) {
            return layer.complete() && s.elsewhere > 0 && s.elsewhereReady == s.elsewhere;
        };
        auto stats = until(layer, close, "the view and the place elsewhere", ready, there);
        require(stats.memory.elsewhere == stats.elsewhere * terrainTileBytes &&
                    stats.memory.needed == needs * terrainTileBytes &&
                    stats.memory.textures() == stats.textureBytes,
                "What is painted for a view elsewhere is not told apart");
        // there and back again with no worker left to paint: what was the view is now elsewhere, and is kept
        painter.hold(fine);
        const size_t before = layer.pace().finished;
        for (int turn = 0; turn < 4; turn++) {
            const bool away = turn % 2 == 0;
            for (int frame = 0; frame < 5; frame++) {
                stats = layer.prepare(away ? other.camera : close.camera, close.viewport, {},
                                      away ? back : there);
                addsUp(stats.coverage);
                require(stats.coverage.late == 0 && near(stats.coverage.detail, viewPixels),
                        "The view comes to a place painted for it and finds tiles late" +
                            told(stats.coverage));
            }
        }
        require(layer.pace().finished == before, "Something was painted though the workers were held");
        painter.release();
        // a place not painted yet gets half the workers, and the view the others as soon as it needs them
        until(
            layer, close, "nothing left to paint",
            [&](const auto& s) { return ready(s) && layer.pace().open == 0; }, there);
        painter.hold(fine);
        const std::array third{TerrainInterest{View({45, 35}, widthM).camera}};
        until(
            layer, close, "the place elsewhere to be begun",
            [&](const auto&) { return painter.waiting == 2; }, third);
        for (int i = 0; i < 30; i++) {
            layer.prepare(close.camera, close.viewport, {}, third);
            SDL_Delay(1);
            require(painter.waiting == 2, "A place elsewhere takes more than half of the workers");
        }
        until(
            layer, View({70, -10}, widthM), "workers for the view",
            [&](const auto&) { return painter.waiting == 4; }, third);
        painter.release();

        // both in one picture: nothing more is painted than for the one alone
        const View beside({20.5, 10}, widthM);
        until(layer, close, "the view", [&](const auto&) { return layer.complete(); });
        stats = layer.prepare(close.camera, close.viewport, {}, std::array{TerrainInterest{close.camera}});
        require(stats.elsewhere == 0 && stats.elsewhereReady == 0,
                "A view of the same place asks for tiles of its own");
        const std::array halfOn{
            TerrainInterest{beside.camera}}; // (half a metre away: a leap, until it rests)
        until(
            layer, close, "the few tiles only the view beside needs",
            [&](const auto& s) { return s.elsewhere < needs / 2 && s.elsewhereReady == s.elsewhere; },
            halfOn);

        // two places named in another order: neither has moved
        const std::array firstThen{TerrainInterest{.camera = other.camera, .id = 1},
                                   TerrainInterest{.camera = View({66, 20}, widthM).camera, .id = 2}},
            secondThen{firstThen[1], firstThen[0]};
        for (int i = 0; i < 100; i++) { // (until they have come to rest)
            stats = layer.prepare(close.camera, close.viewport, {}, firstThen);
            SDL_Delay(10);
        }
        const size_t resting = stats.elsewhere;
        for (int i = 0; i < 5; i++) {
            stats = layer.prepare(close.camera, close.viewport, {}, secondThen);
            require(stats.elsewhere == resting, "A place named in another order is taken to have moved");
            SDL_Delay(10);
        }

        // the two pass by each other: covered all the way, and, with room for all, no tile painted twice
        policy.textureBytes = size_t{1} << 30;
        layer.setPolicy(policy);
        painter.countAnew();
        for (int step = 0; step <= 100; step++) {
            const View one({20 + .5 * step, 10}, widthM), two({70 - .5 * step, 10}, widthM);
            stats = layer.prepare(one.camera, one.viewport, {}, std::array{TerrainInterest{two.camera}});
            addsUp(stats.coverage);
            require(stats.coverage.uncovered == 0, "Two views that pass by each other leave a hole");
            SDL_Delay(2);
        }
        const View end({70, 10}, widthM);
        until(layer, end, "the end of the way", [&](const auto&) { return layer.complete(); }, back);
        require(painter.repeated() == 0, "Tiles two views need at the same time are painted twice");
    }
    { // a place elsewhere gets only what the view leaves
        Painter painter;
        TerrainLayer layer(device, assets, 4, painter.painter());
        const Released released{painter};
        constexpr size_t spare = 8;
        TerrainPolicy policy{
            .resident = true, .mostBytes = (needs + around + spare) * terrainTileBytes, .trace = true};
        layer.setPolicy(policy);
        layer.show(scene(), placement);
        const View other({70, 20}, widthM);
        const std::array there{TerrainInterest{other.camera}};
        bool within = true;
        const auto keepsTo = [&](const auto& s) {
            within = within && besidesResident(s.memory) <= policy.mostBytes;
            return layer.complete();
        };
        auto stats = until(
            layer, close, "the view and a part of the place elsewhere",
            [&](const auto& s) { return keepsTo(s) && s.elsewhereReady > 0 && layer.pace().open == 0; },
            there);
        require(stats.coarser == 0 && stats.elsewhereReady < stats.elsewhere &&
                    stats.memory.ahead == around * terrainTileBytes &&
                    stats.memory.elsewhere <= spare * terrainTileBytes,
                "A view elsewhere takes room from the one that is shown");
        // less room, and the view moves on: the tiles elsewhere give way to it
        policy.mostBytes = (needs + spare / 2) * terrainTileBytes;
        layer.setPolicy(policy);
        const View on({40, 10}, widthM);
        stats = until(layer, on, "the next view", keepsTo, there);
        require(within && stats.coarser == 0, "A view elsewhere keeps its tiles from the one that is shown");
        policy.elsewhereBytes = 0;
        layer.setPolicy(policy);
        layer.show(scene(), placement);
        stats = until(layer, on, "the same level anew", [&](const auto&) { return layer.complete(); }, there);
        for (int i = 0; i < 50; i++) {
            stats = layer.prepare(on.camera, on.viewport, {}, there);
            SDL_Delay(1);
        }
        require(stats.elsewhere > 0 && stats.elsewhereReady == 0, "No share, and yet it was painted");
    }
    { // terrains changed while their tiles are painted
        Painter painter;
        constexpr unsigned workers = 3;
        TerrainLayer layer(device, assets, workers, painter.painter());
        const Released released{painter};
        layer.setPolicy({.resident = true, .showEarlier = false, .trace = true});
        const std::array levels{scene(), scene()};
        TerrainLayerStats stats;
        for (int i = 0; i < 40; i++) {
            layer.show(levels[size_t(i % 2)], placement);
            for (int frame = 0; frame <= i % 4; frame++) {
                stats = layer.prepare(close.camera, close.viewport);
                require(stats.coverage.outdated == 0, "Tiles of an earlier level are shown");
                require(stats.memory.surfaces <= (48 + 2 * workers) * terrainTileBytes,
                        "Painted tiles pile up in the computer's memory");
                SDL_Delay(1);
            }
        }
        stats = until(layer, close, "the last level", [&](const auto&) { return layer.complete(); });
        stats = layer.prepare(close.camera, close.viewport);
        require(stats.memory.needed == needs * terrainTileBytes && stats.memory.unused == 0 &&
                    stats.memory.resident == layer.resident().tiles * terrainTileBytes &&
                    layer.pace().failed == 0,
                "Levels changed while they were painted leave something behind");
        layer.show(nullptr, placement);
        stats = until(layer, close, "nothing", [&](const auto&) { return layer.complete(); });
        require(layer.quads().empty(), "Something is shown of a level that was taken away");
    }
    { // Repeated visits, superseded previews, presentation-only motion and a malformed preview.
        Painter painter;
        TerrainLayer layer(device, assets, 3, painter.painter());
        const Released released{painter};
        layer.setPolicy({.resident = true, .showEarlier = false, .foresee = false, .trace = true});
        const auto level = scene();
        terrain::Finish finish;
        finish.enabled = true;
        const auto ready = [&] {
            return until(layer, close, "the final detail revision", [&](const auto&) {
                return layer.complete() && layer.covered() && layer.pace().open == 0;
            });
        };
        layer.show(level, placement, nullptr, finish);
        const auto expected = ready();
        require(expected.finish.key != 0, "the surface plan is missing");
        auto moved = placement;
        moved.origin.x += .1;
        const size_t painted = layer.pace().finished;
        layer.show(level, moved, nullptr, finish);
        require(ready().finish.key == expected.finish.key && layer.pace().finished == painted,
                "placement repainted an unchanged surface");
        for (int i = 1; i <= 20; i++) {
            layer.show(nullptr, placement);
            until(layer, close, "leave the zone", [&](const auto&) { return layer.complete(); });
            for (unsigned seed : {11u, 27u, 417u}) {
                finish.seed = seed;
                layer.show(level, placement, nullptr, finish);
            }
            const auto stats = ready();
            require(stats.finish.key == expected.finish.key &&
                        stats.memory.resident == expected.memory.resident &&
                        stats.memory.needed == expected.memory.needed &&
                        stats.memory.surfaces <= (48 + 6) * terrainTileBytes && stats.coverage.outdated == 0,
                    "superseded detail data survives leaving the level");
        }
        finish.runoff.stepM = 0;
        layer.show(level, placement, nullptr, finish);
        require(!ready().finish.key && !layer.quads().empty(), "invalid detail has no base fallback");
    }
    { // no room for the whole terrain
        Painter painter;
        TerrainLayer layer(device, assets, 2, painter.painter());
        const Released released{painter};
        layer.setPolicy({.resident = true, .residentBytes = terrainTileBytes});
        layer.show(scene(), placement);
        until(layer, close, "the view", [&](const auto&) { return layer.complete(); });
        require(layer.resident().doesNotFit && layer.resident().tiles == 0 && !layer.covered(),
                "A terrain that does not fit is said not to be covered");
        layer.setPolicy({.resident = true, .residentBytes = 2 * terrainTileBytes});
        until(layer, close, "the coarser tiles", [&](const auto&) { return layer.covered(); });
        require(layer.resident().level == -3, "A coarser level is taken where the finer does not fit");
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << (argc < 2 ? "usage: terrain_layer_tests <staged assets>" : SDL_GetError()) << '\n';
        return argc < 2 ? 1 : 77;
    }
    int result = 0;
    if (SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr)) {
        try {
            run(device, argv[1]);
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            result = 1;
        }
        SDL_DestroyGPUDevice(device);
    } else {
        std::cerr << "skipped, no GPU device: " << SDL_GetError() << '\n';
        result = 77;
    }
    SDL_Quit();
    return result;
}
