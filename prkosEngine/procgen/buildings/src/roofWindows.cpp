// Windows through the roofs of finished buildings: where a roof can be glass, its bays, ribs and bars, and
// the cross-section that is left to draw.
#include "casting.hpp"
#include "prkos/geometry/perspective.hpp"
#include "windows.hpp"
#include <algorithm>
#include <cmath>
#include <optional>

namespace prkos::buildings::detail {
namespace {
/// The roof is looked at this often along its length.
constexpr double stationM = .1;
/// How far its middle may lie from where the room was drawn, and how thick and how steep it may be: in the
/// corners, where it turns into a wall, it is thicker and steeper.
constexpr double strayM = .6, thinShare = .5, thickShare = 1.7, steepest = .8;
/// So much stays roof at the end of a stretch, so much of the sky over it is free, and so far from a support
/// on it it stays closed.
constexpr double endM = .2, skyM = .3, supportM = .25;
/// A shorter stretch stays closed, and so far from the edges of the roof as it shows a frame stays.
constexpr double leastM = 1, marginM = .07;
/// The rounded corner either side of a roof is about this long: a window that ends there is not cut short.
constexpr double steepM = 1.6;

/// Where the vertical line at an x crosses a ring of the section.
struct Crossing {
    size_t ring, edge;
    double y;
    bool enters; ///< Downwards, into the solid: the edge runs right.
};
WorldPoint on(const Ring& ring, size_t edge, double x) {
    const auto a = ring[edge], b = ring[(edge + 1) % ring.size()];
    return {x, a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x)};
}
std::vector<Crossing> crossingsAt(std::span<const SectionRing> section, double x) {
    std::vector<Crossing> found;
    for (size_t r = 0; r < section.size(); ++r) {
        const auto& ring = section[r].ring;
        for (size_t k = 0; k < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            if ((a.x <= x) != (b.x <= x)) {
                found.push_back({r, k, on(ring, k, x).y, b.x > a.x});
            }
        }
    }
    std::ranges::sort(found, {}, &Crossing::y);
    return found;
}
double slope(const Ring& ring, size_t edge) {
    const auto a = ring[edge], b = ring[(edge + 1) % ring.size()];
    return std::abs(b.y - a.y) / std::abs(b.x - a.x);
}

/// The roof at an x: its two faces.
struct Cover {
    Crossing top, ceiling;
};
/// The stretch of a ring from `from` on edge `first` to `to` on edge `last`, as the ring runs; nothing when
/// it turns back on the way. Left to right, whichever way it runs.
std::optional<std::vector<WorldPoint>> stretch(const Ring& ring, size_t first, double from, size_t last,
                                               double to) {
    const double way = to > from ? 1 : -1;
    std::vector<WorldPoint> line{on(ring, first, from)};
    for (size_t k = first; k != last;) {
        k = (k + 1) % ring.size();
        const auto p = ring[k];
        if ((p.x - line.back().x) * way < 0 || (to - p.x) * way < 0) {
            return std::nullopt;
        }
        if ((p.x - line.back().x) * way > 1e-6 && (to - p.x) * way > 1e-6) {
            line.push_back(p);
        }
    }
    line.push_back(on(ring, last, to));
    if (way < 0) {
        std::ranges::reverse(line);
    }
    return line;
}
double distanceTo(const Ring& ring, WorldPoint p) {
    double best = 1e300;
    for (size_t k = 0; k < ring.size(); ++k) {
        const auto a = ring[k], e = minus(ring[(k + 1) % ring.size()], a);
        const double t = std::clamp(dot(minus(p, a), e) / std::max(dot(e, e), 1e-12), 0., 1.);
        best = std::min(best, length(minus(p, plus(a, times(e, t)))));
    }
    return best;
}

/// The roof of one room.
class Roof {
public:
    Roof(const Building& b, const Bounds& h, const Style& s, std::span<const Building> all,
         const Surroundings& a)
        : building(b), hollow(h), style(s), built(all), around_(a) {}

    /// The roof at `x` where it can be glass there.
    std::optional<Cover> at(double x) const {
        const double middle = hollow.top - style.wallM / 2;
        const auto crossings = crossingsAt(building.section, x);
        std::optional<Cover> best;
        double nearest = strayM, above = -1e300;
        bool indoors = false; // a floor: it may run out through a doorway as one edge with the roof
        for (size_t k = 0; k + 1 < crossings.size(); ++k) {
            const auto &top = crossings[k], &under = crossings[k + 1];
            const double off = std::abs((top.y + under.y) / 2 - middle);
            if (top.enters && !under.enters && off < nearest) {
                nearest = off;
                best = {top, under};
                above = k ? crossings[k - 1].y : -1e300;
                indoors = k && building.section[crossings[k - 1].ring].inner[crossings[k - 1].edge];
            }
        }
        if (!best) {
            return std::nullopt;
        }
        const auto& [top, ceiling] = *best;
        const auto &outer = building.section[top.ring], &inner = building.section[ceiling.ring];
        const double thick = ceiling.y - top.y;
        const WorldPoint over{x, top.y - skyM};
        if (indoors || outer.inner[top.edge] || !inner.inner[ceiling.edge] ||
            thick < thinShare * style.wallM || thick > thickShare * style.wallM ||
            slope(outer.ring, top.edge) > steepest || slope(inner.ring, ceiling.edge) > steepest ||
            above > over.y || (around_.rock && (around_.rock(over) || around_.rock({x, top.y - .05})))) {
            return std::nullopt;
        }
        const WorldPoint on{x, top.y};
        for (const auto& other : built) {
            const auto near = [&](const Bounds& b) {
                return x > b.left - 1 && x < b.right + 1 && top.y > b.top - 1 && top.y < b.bottom + 1;
            };
            if (!near(other.bounds)) {
                continue;
            }
            if (&other != &building) {
                for (const auto& crossing : crossingsAt(other.section, x)) {
                    if (crossing.y > over.y && crossing.y < ceiling.y) {
                        return std::nullopt;
                    }
                }
            }
            for (const auto& support : other.supports) {
                for (const auto& ring : support.outline) {
                    if (insidePolygon(on, ring) || distanceTo(ring, on) < supportM) {
                        return std::nullopt;
                    }
                }
            }
        }
        return best;
    }
    std::optional<RoofStretch> stretchOver(double left, double right) const {
        const auto a = at(left), b = at(right);
        if (!a || !b || a->top.ring != b->top.ring || a->ceiling.ring != b->ceiling.ring) {
            return std::nullopt;
        }
        auto top = stretch(building.section[a->top.ring].ring, a->top.edge, left, b->top.edge, right);
        auto ceiling =
            stretch(building.section[a->ceiling.ring].ring, b->ceiling.edge, right, a->ceiling.edge, left);
        if (!top || !ceiling) {
            return std::nullopt;
        }
        return RoofStretch{std::move(*top), std::move(*ceiling), style.depthM};
    }

private:
    const Building& building;
    const Bounds& hollow;
    const Style& style;
    std::span<const Building> built;
    const Surroundings& around_;
};

} // namespace

void addRoofWindows(Building& building, const Room& room, const Bounds& hollow, const Style& style,
                    std::span<const Building> built, const Surroundings& around_,
                    std::span<const CastWindow* const> previous) {
    if (std::ranges::none_of(room.windows, &Window::roof)) {
        return;
    }
    const Roof roof(building, hollow, style, built, around_);
    // The stretches of the roof that can have windows, whatever is wanted there.
    std::vector<RoofStretch> stretches;
    const int stations = std::max(1, int(std::ceil((hollow.right - hollow.left) / stationM)));
    std::optional<double> since;
    double last = hollow.left;
    for (int k = 0; k <= stations; ++k) {
        const double x = hollow.left + (hollow.right - hollow.left) * k / stations;
        const bool open = roof.at(x).has_value();
        if (open && !since) {
            since = x;
        }
        if (since && (!open || k == stations)) {
            const double left = *since + endM, right = (open ? x : last) - endM;
            if (right - left > leastM) {
                if (auto found = roof.stretchOver(left, right)) {
                    stretches.push_back(std::move(*found));
                }
            }
            since.reset();
        }
        last = x;
    }
    // Laid out flat: the front, over it the top as the view shows it, and over that the back, as high as the
    // front. So a window's middle lies halfway back, and it reaches as far over the one edge as over the
    // other. The layout must not change with the view: it is taken as the default view shows it.
    const double lift = Perspective{}.rise * style.depthM;
    WindowSite site{room.id, 0, style.wallM, true, {}, marginM, {}, {}, {}};
    double high = 1e300, low = -1e300;
    for (const auto& stretch : stretches) {
        Ring shown;
        for (const auto p : stretch.top) {
            const double back = p.y - lift - (heightOn(stretch.ceiling, p.x) - p.y);
            shown.push_back({p.x, back});
            high = std::min(high, back);
        }
        for (size_t k = stretch.ceiling.size(); k-- > 0;) {
            shown.push_back(stretch.ceiling[k]);
            low = std::max(low, stretch.ceiling[k].y);
        }
        site.wall.push_back(std::move(shown));
    }
    std::vector<CastWindow> done; // of this roof
    for (size_t w = 0; w < room.windows.size(); ++w) {
        auto window = room.windows[w];
        if (!window.roof) {
            continue;
        }
        const double left = std::max(window.bounds.left, hollow.left),
                     right = std::min(window.bounds.right, hollow.right);
        double free = 0;
        for (const auto& stretch : stretches) {
            free +=
                std::max(0., std::min(right, stretch.top.back().x) - std::max(left, stretch.top.front().x));
        }
        window.bounds = {left, right, high - 1, low + 1};
        CastWindow cast;
        cast.owner = room.id;
        cast.index = w;
        cast.thicknessM = style.wallM;
        cast.roof = true;
        if (free > 0 && window.kind != WindowKind::Vent) {
            cast = castWindow(window, w, site, done, previous);
        }
        cast.limited = cast.limited || free < right - left - 2 * (endM + steepM);
        done.push_back(cast);
        building.windows.push_back(std::move(cast));
    }
    for (auto& stretch : stretches) {
        const auto inIt = [&](const WindowFrame& frame) {
            const double x = frame.outer.front().x;
            return x > stretch.top.front().x && x < stretch.top.back().x;
        };
        if (std::ranges::any_of(done,
                                [&](const auto& cast) { return std::ranges::any_of(cast.frames, inIt); })) {
            building.roofs.push_back(std::move(stretch));
        }
    }
}
} // namespace prkos::buildings::detail
