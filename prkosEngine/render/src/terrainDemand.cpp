#include "terrainDemand.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <span>
#include <tuple>

namespace prkos::paint {
namespace {
using sokrat::MovingView;
using sokrat::Stay;
using sokrat::Use;
using Box = std::array<double, 4>; ///< Left, top, right, bottom, cells.

/// What softens a shadow reads so many pixels beside it.
constexpr double softPixels = 16;

Box joined(const Box& a, const Box& b) {
    return {std::min(a[0], b[0]), std::min(a[1], b[1]), std::max(a[2], b[2]), std::max(a[3], b[3])};
}
MovingView moved(MovingView view, double dx, double dy, double wider) {
    view.edge = {view.edge[0] + dx - wider, view.edge[1] + dy - wider, view.edge[2] + dx + wider,
                 view.edge[3] + dy + wider};
    return view;
}
/// Call `with(ix, iy)` for the tiles of a level that meet `box` within the world.
template <class With> void eachTile(const TileDemand& d, int level, const Box& box, With with) {
    const double n = 1 << (finestTileLevel - level);
    const int x0 = std::max(0, int(std::floor(box[0] / n))), y0 = std::max(0, int(std::floor(box[1] / n)));
    const int x1 = int(std::ceil(std::min(box[2], d.world[0]) / n)),
              y1 = int(std::ceil(std::min(box[3], d.world[1]) / n));
    for (int iy = y0; iy < y1; iy++) {
        for (int ix = x0; ix < x1; ix++) {
            with(ix, iy);
        }
    }
}
/// When what lies in `cells` can shadow a part of the view: while the view, moved towards the light by up to
/// the shadows' reach, meets it. In steps under a cell, and wider by half of one, so that nothing is missed.
Stay casts(const TileDemand& d, const MovingView& view, double soft, const sokrat::Cells& cells) {
    const double reach = std::max(std::abs(d.shadow[0]), std::abs(d.shadow[1]));
    const int steps = std::max(1, int(std::ceil(reach)));
    const double wider = soft + reach / steps / 2;
    Stay stay;
    for (int i = 0; i <= steps; i++) {
        const double share = double(i) / steps;
        stay.join(stayOf(moved(view, d.shadow[0] * share, d.shadow[1] * share, wider), cells));
    }
    return stay;
}
} // namespace

void tileWishes(const TileDemand& d, std::vector<TileWish>& out) {
    out.clear();
    const double forEver = std::numeric_limits<double>::infinity();
    const bool moves = d.horizon > 0 && d.view.speed != std::array<double, 4>{};
    const double width = d.view.edge[2] - d.view.edge[0];
    const double soft = std::max(.25, softPixels / (d.pixelsPerUnit * cellUnits));

    // From when to when the view takes tiles of which level: looked up at a few moments, and where it
    // changes between two of them both levels are asked for.
    struct Span {
        int level{};
        double from{}, to{};
    };
    constexpr int moments = 8;
    const auto taken = [&d](int level) { return std::max(level - d.coarser, coarsestTileLevel); };
    std::array<Span, moments + 1> spans{{{taken(d.level), 0, 0}}};
    size_t count = 1;
    for (int i = 1; moves && i <= moments; i++) {
        const double at = d.horizon * i / moments;
        const Box box = d.view.after(at).edge;
        const double later = std::max(box[2] - box[0], width / 64);
        const int level = taken(terrainTileLevel(d.pixelsPerUnit * width / later, d.detail));
        spans[count - 1].to = at;
        if (level != spans[count - 1].level) {
            spans[count++] = {level, d.horizon * (i - 1) / moments, at};
        }
    }
    for (size_t i = 0; i < count; i++) {
        const auto [level, from, to] = spans[i];
        const bool first = i == 0, last = i + 1 == count;
        const double length = std::max(to - from, 1e-9);
        const MovingView view{d.view.after(from).edge, moves ? d.view.speed : std::array<double, 4>{}};
        const Box seen = joined(view.edge, view.after(to - from).edge);
        const Box shade = joined(seen, {seen[0] + d.shadow[0], seen[1] + d.shadow[1], seen[2] + d.shadow[0],
                                        seen[3] + d.shadow[1]});
        const double tile = 1 << (finestTileLevel - level);
        const MovingView round{moved(d.view, 0, 0, tile).edge, {}}; // a tile's width round the view
        const Box reached{shade[0] - soft - 1, shade[1] - soft - 1, shade[2] + soft + 1, shade[3] + soft + 1};
        eachTile(d, level, first ? joined(reached, round.edge) : reached, [&](int ix, int iy) {
            const sokrat::Cells cells = cellsOfTile(level, ix, iy);
            TileWish wish{.level = level, .ix = ix, .iy = iy};
            wish.tie = std::hypot((cells.x0 + cells.x1 - view.edge[0] - view.edge[2]) / 2,
                                  (cells.y0 + cells.y1 - view.edge[1] - view.edge[3]) / 2);
            const Stay sees = stayOf(view, cells);
            const Stay shades = sees.enters > 0 ? casts(d, view, soft, cells) : sees;
            Stay stay = sees;
            if (sees.enters < length) {
                wish.use = Use::View;
            } else if (shades.enters < length) {
                wish.use = Use::Caster;
                stay = shades;
            } else if (first && stayOf(round, cells).ever()) {
                wish.use = Use::Around;
                stay = {d.horizon, forEver};
            } else {
                return;
            }
            wish.now = first && (sees.enters <= 0 || shades.enters <= 0);
            wish.needed = from + stay.enters;
            wish.until = (last ? from + stay.leaves : std::min(from + stay.leaves, to)) - d.worth;
            out.push_back(wish);
        });
    }
}

namespace {
/// Add `others` to the wishes, each tile once.
void merge(std::span<const TileWish> others, std::vector<TileWish>& wishes) {
    const auto place = [](const TileWish& w) { return std::tuple(w.level, w.iy, w.ix); };
    std::vector<std::size_t> known(wishes.size()); // by place, to find them
    std::iota(known.begin(), known.end(), std::size_t{0});
    const auto placeOf = [&](std::size_t i) { return place(wishes[i]); };
    std::ranges::sort(known, {}, placeOf);
    for (const TileWish& w : others) {
        const auto same = std::ranges::lower_bound(known, place(w), {}, placeOf);
        if (same == known.end() || placeOf(*same) != place(w)) {
            wishes.push_back(w); // (beyond those in `known`: `others` has each tile once)
            continue;
        }
        TileWish& both = wishes[*same];
        both.use = std::min(both.use, w.use);
        both.elsewhere = both.elsewhere && w.elsewhere;
        both.needed = std::min(both.needed, w.needed);
        both.until = std::max(both.until, w.until);
    }
}
} // namespace

void alsoWishes(TileDemand there, double soonest, std::vector<TileWish>& wishes) {
    const bool certain = soonest <= there.horizon; // as near as what the shown view is foreseen to need
    there.horizon += soonest;
    std::vector<TileWish> others;
    tileWishes(there, others);
    std::erase_if(others, [&](TileWish& w) {
        w.needed = std::max(w.needed, soonest);
        w.now = false;
        w.elsewhere = !certain;
        return w.use == Use::Around || w.until <= soonest;
    });
    merge(others, wishes);
}

void wayWishes(TileDemand part, double from, double to, std::vector<TileWish>& wishes) {
    part.horizon = to - from;
    std::vector<TileWish> others;
    tileWishes(part, others);
    std::erase_if(others, [&](TileWish& w) {
        // (what stays beyond this part is in the next one, as far as it is seen there)
        w.until = from + std::min(w.until, to - from);
        w.needed += from;
        w.now = false;
        return w.use == Use::Around;
    });
    merge(others, wishes);
}
} // namespace prkos::paint
