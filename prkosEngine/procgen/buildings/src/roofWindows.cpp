// Windows through the roofs of finished buildings: where a roof can be glass, its bays, ribs and bars, and
// the cross-section that is left to draw.
#include "casting.hpp"
#include "windowLayout.hpp"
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
constexpr double endM = .3, skyM = .3, supportM = .25;
/// How wide a bay is when nothing else is asked for, and at least.
constexpr double bayM = 1.3, leastBayM = .5;
/// How unlike the bays may be, how thick the bars are, and how far their middles go back at most.
constexpr double unevenShare = .3, barThickM = .13, bowM = .3;
/// A roof deeper than this has two bars between its first and its last.
constexpr double deepM = 5;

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
Ring around(const std::vector<WorldPoint>& top, const std::vector<WorldPoint>& ceiling) {
    Ring ring = top;
    ring.insert(ring.end(), ceiling.rbegin(), ceiling.rend());
    return ring;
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
    std::optional<RoofBay> bay(double left, double right) const {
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
        return RoofBay{std::move(*top), std::move(*ceiling)};
    }

private:
    const Building& building;
    const Bounds& hollow;
    const Style& style;
    std::span<const Building> built;
    const Surroundings& around_;
};

/// How far the bays of a stretch reach, left to right.
std::vector<std::pair<double, double>> divided(double left, double right, const Window& window, double wanted,
                                               LayoutRandom& random) {
    const double wide = right - left;
    const int most = std::max(1, int((wide + window.ribM) / (leastBayM + window.ribM)));
    const int count = std::clamp(int(std::lround((wide + window.ribM) / (wanted + window.ribM))), 1, most);
    std::vector<double> shares;
    double sum = 0;
    for (int k = 0; k < count; ++k) {
        shares.push_back(1 + unevenShare * window.variety * random.around());
        sum += shares.back();
    }
    // What is glass, less what the narrowest bay needs, goes by the shares.
    const double glass = wide - (count - 1) * window.ribM, least = std::min(leastBayM, glass / count);
    std::vector<std::pair<double, double>> bays;
    double x = left;
    for (const double share : shares) {
        const double w = least + (glass - count * least) * share / sum;
        bays.push_back({x, x + w});
        x += w + window.ribM;
    }
    return bays;
}

/// Part of a ring while it is put together again: a point and what holds of the edge after it.
void append(SectionRing& to, WorldPoint p, bool inner, double depth) {
    to.ring.push_back(p);
    to.inner.push_back(inner);
    to.depth.push_back(depth);
}
/// Append a ring from `from` on edge `first` to `to` on edge `last`, the way it runs, round it where `to`
/// lies before `from` on one edge; then a straight cut follows.
void run(SectionRing& out, const SectionRing& ring, size_t first, WorldPoint from, size_t last,
         WorldPoint to) {
    const size_t n = ring.ring.size();
    append(out, from, ring.inner[first], ring.depth[first]);
    const auto start = ring.ring[first];
    const bool round = first == last && length(minus(to, start)) < length(minus(from, start));
    for (size_t left = round ? n : (last + n - first) % n, k = first; left > 0; --left) {
        k = (k + 1) % n;
        if (length(minus(ring.ring[k], out.ring.back())) > 1e-6 && length(minus(ring.ring[k], to)) > 1e-6) {
            append(out, ring.ring[k], ring.inner[k], ring.depth[k]);
        } else {
            out.inner.back() = ring.inner[k];
            out.depth.back() = ring.depth[k];
        }
    }
    append(out, to, false, ring.depth[last]);
}
} // namespace

void addRoofWindows(Building& building, const Room& room, const Bounds& hollow, const Style& style,
                    std::span<const Building> built, const Surroundings& around_) {
    const Roof roof(building, hollow, style, built, around_);
    std::vector<std::pair<double, double>> taken; // by the windows before
    for (size_t w = 0; w < room.windows.size(); ++w) {
        const auto& window = room.windows[w];
        if (window.kind != WindowKind::Roof) {
            continue;
        }
        CastWindow cast;
        cast.owner = room.id;
        cast.index = w;
        cast.faceM = style.depthM;
        cast.thicknessM = style.wallM;
        const double from = std::max(window.bounds.left, hollow.left),
                     to = std::min(window.bounds.right, hollow.right);
        // The stretches of roof that can be glass.
        std::vector<std::pair<double, double>> free;
        const int stations = std::max(1, int(std::ceil((to - from) / stationM)));
        std::optional<double> since;
        double last = from;
        for (int k = 0; k <= stations && to > from; ++k) {
            const double x = from + (to - from) * k / stations;
            const bool open = roof.at(x) && std::ranges::none_of(taken, [&](const auto& t) {
                                  return x > t.first - endM && x < t.second + endM;
                              });
            if (open && !since) {
                since = x;
            }
            if (since && (!open || k == stations)) {
                free.push_back({*since, open ? x : last});
                since.reset();
            }
            last = x;
        }
        cast.limited = free.size() != 1 || free[0].second - free[0].first < to - from - 1e-6;
        double glass = 0;
        for (auto& [left, right] : free) {
            left += endM;
            right -= endM;
            glass += std::max(0., right - left);
        }
        std::erase_if(free, [](const auto& f) { return f.second - f.first < leastBayM; });
        const double wanted = window.cells > 0 ? glass / window.cells : bayM;
        LayoutRandom random(window.seed + 0x700fu);
        for (const auto& [left, right] : free) {
            if (const auto whole = roof.bay(left, right)) {
                cast.area.push_back(around(whole->top, whole->ceiling));
            }
            WindowFrame frame;
            for (const auto& [a, b] : divided(left, right, window, wanted, random)) {
                if (auto bay = roof.bay(a, b)) {
                    const auto ring = around(bay->top, bay->ceiling);
                    frame.panes.push_back({ring, std::vector<float>(ring.size(), 0.f)});
                    cast.bays.push_back(std::move(*bay));
                }
            }
            if (!frame.panes.empty() && !cast.area.empty()) {
                frame.outer = frame.mouth = cast.area.back();
                cast.frames.push_back(std::move(frame));
                taken.push_back({left, right});
            }
        }
        if (!cast.bays.empty()) {
            // One along the front, one on the rear wall, and between them one or two.
            const double bar = window.frameM, deep = style.depthM;
            const double bow = bowM * window.organic;
            cast.bars.push_back({0, bar, barThickM, 0});
            const int between = deep > deepM ? 2 : deep > 4 * bar ? 1 : 0;
            for (int k = 1; k <= between; ++k) {
                const double at = deep * (k + .15 * window.organic * random.around()) / (between + 1);
                cast.bars.push_back({at, at + bar, barThickM, bow * random.around()});
            }
            cast.bars.push_back({deep - bar, deep, barThickM, 0});
        }
        building.windows.push_back(std::move(cast));
    }
}

std::vector<SectionRing> openedSection(std::span<const SectionRing> section,
                                       std::span<const CastWindow> windows) {
    std::vector<SectionRing> open(section.begin(), section.end());
    for (const auto& window : windows) {
        for (const auto& bay : window.bays) {
            const auto find = [&](WorldPoint p, bool enters) {
                std::optional<Crossing> best;
                for (const auto& crossing : crossingsAt(open, p.x)) {
                    if (crossing.enters == enters && std::abs(crossing.y - p.y) < 1e-3) {
                        best = crossing;
                    }
                }
                return best;
            };
            const auto topLeft = bay.top.front(), topRight = bay.top.back(), underLeft = bay.ceiling.front(),
                       underRight = bay.ceiling.back();
            const auto a = find(topLeft, true), b = find(topRight, true), c = find(underRight, false),
                       d = find(underLeft, false);
            if (!a || !b || !c || !d || a->ring != b->ring || c->ring != d->ring) {
                continue; // windows of two rooms over each other: the first has it
            }
            const auto outer = open[a->ring], inner = open[c->ring];
            // The outer face goes left to right and the ceiling right to left: cut across at both ends, what
            // was one ring falls in two (a rib and the rest), and what were two become one.
            if (a->ring == c->ring) {
                SectionRing right, left;
                run(right, outer, b->edge, topRight, c->edge, underRight);
                run(left, outer, d->edge, underLeft, a->edge, topLeft);
                open[a->ring] = std::move(left);
                open.push_back(std::move(right));
            } else {
                SectionRing joined;
                run(joined, outer, b->edge, topRight, a->edge, topLeft);
                run(joined, inner, d->edge, underLeft, c->edge, underRight);
                open[a->ring] = std::move(joined);
                open.erase(open.begin() + std::ptrdiff_t(c->ring));
            }
        }
    }
    return open;
}
} // namespace prkos::buildings::detail
