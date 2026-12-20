// engine.render.terrain-demand: which tiles a view asks for, against a plain walk over time and space. Every
// tile a view holds now or will hold within its horizon, at the level it then has, is asked for by the time
// it is needed; so is every tile a shadow in the view may come from; none is asked for twice. With another
// view that may be shown next, what the shown one asks for stays as it was, and the other's tiles are asked
// for once, no earlier than it can be shown. No GPU.
#include "render/src/terrainDemand.hpp"

#include <cmath>
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <tuple>

using namespace prkos;
using namespace prkos::paint;

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
using Found = std::map<std::tuple<int, int, int>, TileWish>;
Found sorted(const TileDemand& demand, const std::vector<TileWish>& wishes) {
    Found found;
    for (const TileWish& w : wishes) {
        require(found.emplace(std::tuple(w.level, w.ix, w.iy), w).second, "A tile is asked for twice");
        const auto c = cellsOfTile(w.level, w.ix, w.iy);
        require(c.x0 >= 0 && c.y0 >= 0 && c.x0 < demand.world[0] && c.y0 < demand.world[1],
                "A tile lies outside the world");
    }
    return found;
}
Found find(const TileDemand& demand) {
    std::vector<TileWish> wishes;
    tileWishes(demand, wishes);
    return sorted(demand, wishes);
}
/// The tile of a level at a place.
const TileWish* at(const Found& found, int level, double x, double y) {
    const double n = 1 << (finestTileLevel - level);
    const auto wish = found.find({level, int(std::floor(x / n)), int(std::floor(y / n))});
    return wish == found.end() ? nullptr : &wish->second;
}

void run() {
    std::mt19937 random(3);
    const auto pick = [&](double from, double to) {
        return std::uniform_real_distribution(from, to)(random);
    };
    for (int round = 0; round < 200; round++) {
        const double width = std::exp(pick(std::log(4.), std::log(60.))), height = width * 9 / 16;
        const double x = pick(-4, 100), y = pick(-4, 50);
        TileDemand demand{.view = {.edge = {x, y, x + width, y + height}},
                          .pixelsPerUnit = 1280 / (width * cellUnits),
                          .world = {120, 60},
                          .shadow = {pick(-7, 7), pick(-7, 0)}};
        demand.level = terrainTileLevel(demand.pixelsPerUnit, demand.detail);
        demand.coarser = round % 3; // what does not fit is taken coarser, now and later alike
        const bool moves = round % 4 != 0;
        if (moves) {
            const double dx = pick(-40, 40), dy = pick(-40, 40), grow = pick(-.3, 2) * width;
            demand.view.speed = {dx - grow / 2, dy - grow * 9 / 32, dx + grow / 2, dy + grow * 9 / 32};
            demand.horizon = .6;
        }
        const Found found = find(demand);
        for (int i = 0; i < 400; i++) {
            // a point of the view at some moment, and one its shadow may come from
            const double t = moves ? pick(0, demand.horizon) : 0;
            const auto e = demand.view.after(t).edge;
            const double px = pick(e[0], e[2]), py = pick(e[1], e[3]);
            const double share = i % 2 ? pick(0, 1) : 0;
            const double sx = px + demand.shadow[0] * share, sy = py + demand.shadow[1] * share;
            if (sx < 0 || sy < 0 || sx >= demand.world[0] || sy >= demand.world[1]) {
                continue;
            }
            const int own = terrainTileLevel(demand.pixelsPerUnit * width / (e[2] - e[0]), demand.detail);
            const int level = std::max(own - demand.coarser, coarsestTileLevel);
            const TileWish* wish = at(found, level, sx, sy);
            require(wish && wish->use != sokrat::Use::Around, "A tile the view needs is not asked for");
            require(share > 0 || wish->use == sokrat::Use::View, "A tile in view is asked for as a caster");
            // (a caster that comes into view is asked for by when it does)
            require(wish->needed <= t + 1e-9 || share > 0, "A tile is asked for later than it is needed");
            if (t == 0) {
                require(wish->now, "A tile of this frame is not marked as one");
            }
        }
        for (const auto& [key, wish] : found) { // none of a level no moment of the view has
            require(std::get<0>(key) <= std::max(demand.level - demand.coarser, coarsestTileLevel) ||
                        demand.view.speed[2] < demand.view.speed[0],
                    "A tile finer than the view takes is asked for");
        }
        if (!moves) {
            for (const auto& [key, wish] : found) {
                require(wish.now == (wish.use != sokrat::Use::Around) && std::isinf(wish.until),
                        "A resting view needs what it needs now, for good, and what lies around it");
            }
        }
    }
    // two views, side by side, one over the other, or far apart
    for (int round = 0; round < 200; round++) {
        const auto view = [&](double x, double y, double width) {
            TileDemand demand{.view = {.edge = {x, y, x + width, y + width * 9 / 16}},
                              .pixelsPerUnit = 1280 / (width * cellUnits),
                              .world = {120, 60},
                              .shadow = {-5, -4},
                              .horizon = .6};
            demand.level = terrainTileLevel(demand.pixelsPerUnit, demand.detail);
            return demand;
        };
        TileDemand shown = view(pick(0, 100), pick(0, 50), 6);
        TileDemand next = view(shown.view.edge[0] + pick(-20, 20), shown.view.edge[1] + pick(-10, 10), 6);
        const double drift = round % 2 ? pick(-30, 30) : 0, soonest = pick(.5, 2);
        next.view.speed = {drift, 0, drift, 0};
        std::vector<TileWish> wishes;
        tileWishes(shown, wishes);
        const Found alone = sorted(shown, wishes);
        alsoWishes(next, soonest, wishes);
        const Found both = sorted(shown, wishes);
        for (const auto& [key, wish] : both) {
            const auto before = alone.find(key);
            require(wish.elsewhere == (before == alone.end() && soonest > shown.horizon),
                    "A tile is not told to be the other view's alone, or wrongly so");
            if (before != alone.end()) {
                const TileWish& own = before->second;
                require(wish.now == own.now && wish.needed <= own.needed && wish.until >= own.until &&
                            wish.use <= own.use && wish.needed >= std::min(own.needed, soonest),
                        "Another view takes something from what the shown one asks for");
            } else {
                require(!wish.now && wish.needed >= soonest && wish.until > soonest,
                        "A tile is asked for before the other view can be shown, or after it is left");
            }
        }
        require(alone.size() <= both.size(), "Another view takes tiles away");
        for (int i = 0; i < 200; i++) { // what the other view holds once it is shown
            const double t = soonest + pick(0, .6);
            const auto e = next.view.after(t).edge;
            const double px = pick(e[0], e[2]), py = pick(e[1], e[3]);
            if (px < 0 || py < 0 || px >= next.world[0] || py >= next.world[1]) {
                continue;
            }
            const TileWish* wish = at(both, next.level, px, py);
            require(wish && wish->use == sokrat::Use::View && wish->needed <= t + 1e-9,
                    "A tile the other view will need is not asked for in time");
        }
    }
    // a tile that would be seen too shortly has no use left to wait for
    TileDemand falls{.view = {{0, 0, 6, 4}, {0, 300, 0, 300}},
                     .level = 3,
                     .pixelsPerUnit = 6.7,
                     .world = {120, 60},
                     .horizon = .6,
                     .worth = .1};
    for (const auto& [key, wish] : find(falls)) {
        require(wish.use != sokrat::Use::View || wish.until < wish.needed,
                "At 300 cells a second no tile is seen for a tenth of a second");
    }
}
} // namespace

int main() {
    try {
        run();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
