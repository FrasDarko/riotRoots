#include "platforms.hpp"
#include "casting.hpp"
#include "prkos/geometry/contours.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <optional>

namespace prkos::buildings {
bool Platform::valid() const {
    const auto in = [](double v, double low, double high) {
        return std::isfinite(v) && v >= low && v <= high;
    };
    if (points.size() < 2 || !in(thicknessM, .1, 2) || !in(endRoundingM, 0, 1) || !in(jointRadiusM, 0, 5) ||
        !in(depthM, .5, 20) || !in(ribM, .1, 2)) {
        return false;
    }
    const double steepest = std::tan(platformSlopeDeg * std::numbers::pi / 180) * (1 + 1e-9);
    int sense = 0;
    for (size_t k = 0; k + 1 < points.size(); ++k) {
        const auto a = points[k], b = points[k + 1];
        if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) || !std::isfinite(b.y)) {
            return false;
        }
        const double dx = b.x - a.x, dy = b.y - a.y;
        const int s = dx > 1e-6 ? 1 : dx < -1e-6 ? -1 : 0;
        if (s == 0 || (sense != 0 && s != sense) || std::abs(dy) > steepest * std::abs(dx)) {
            return false;
        }
        sense = s;
    }
    return true;
}

namespace detail {
namespace {
using geometry::BooleanOp;
/// A joined end is drawn on this share of the slab's thickness into what it joins, at most `joinDepthM`;
/// less, in steps of `joinStepM`, where it would come out on the far side.
constexpr double joinShare = .5, joinDepthM = .25, joinStepM = .05;

// offsets meeting in mitres.
Ring undersideOf(std::span<const WorldPoint> top, double thickness) {
    const size_t n = top.size();
    Ring bottom;
    for (size_t k = 0; k < n; ++k) {
        if (k == 0 || k + 1 == n) {
            const auto along = k == 0 ? unit(minus(top[1], top[0])) : unit(minus(top[k], top[k - 1]));
            bottom.push_back(plus(top[k], times(downward(along), thickness)));
            continue;
        }
        const auto a = downward(unit(minus(top[k], top[k - 1]))),
                   b = downward(unit(minus(top[k + 1], top[k])));
        const auto m = unit(plus(a, b));
        bottom.push_back(plus(top[k], times(m, thickness / std::max(dot(m, a), .25))));
    }
    return bottom;
}
Ring slabRing(std::span<const WorldPoint> top, std::span<const WorldPoint> bottom) {
    Ring ring(top.begin(), top.end());
    ring.insert(ring.end(), bottom.rbegin(), bottom.rend());
    return ring;
}

// The cast of a slab under `top`: the top exactly, the underside's corners round, a free end's lower corner
// by `endRounding`, a joined end square. Edges 0 to n - 2 are the top, n - 1 the right end, n to 2n - 2 the
// underside and 2n - 1 the left end.
Region castSlab(const Ring& top, double d, double endRounding, bool joinedStart, bool joinedEnd,
                size_t owner) {
    const size_t n = top.size();
    const auto ring = slabRing(top, undersideOf(top, d));
    const size_t m = ring.size();
    std::vector<std::uint32_t> labels(m, sectionLabel(false, false, owner));
    std::fill(labels.begin(), labels.begin() + std::ptrdiff_t(n - 1), sectionLabel(false, true, owner));
    std::vector<double> lengths(m), reach(m, 0.);
    for (size_t i = 0; i < m; ++i) {
        lengths[i] = length(minus(ring[(i + 1) % m], ring[i]));
    }
    for (size_t i = n; i < m; ++i) {
        const double turn = turnAt(ring[i - 1], ring[i], ring[(i + 1) % m]);
        double radius = turn > 0 ? d : 2 * d; // the underside's bends: concentric with the line, or wider
        if (i == n) {
            radius = joinedEnd ? 0. : endRounding;
        } else if (i + 1 == m) {
            radius = joinedStart ? 0. : endRounding;
        }
        reach[i] = std::max(0., std::min({radius * std::tan(std::min(std::abs(turn), 3.) / 2),
                                          edgeShare * lengths[i - 1], edgeShare * lengths[i]}));
    }
    std::vector<size_t> edgeOf, stretches;
    const auto controls = ringControls(
        ring, reach, [](size_t, double) { return 0.; }, [&](size_t e) { return lengths[e]; }, &edgeOf);
    geometry::LabelledRing cast{geometry::smoothRing(controls, chordM, &stretches), {}, {}};
    for (const auto k : stretches) {
        cast.labels.push_back(labels[edgeOf[k]]);
    }
    if (cast.ring.size() < 3) {
        return {};
    }
    return geometry::combine(Region{std::move(cast)}, {}, BooleanOp::Union);
}

/// A joined end of a slab's cast runs on into the cast of what it joins at most this far, in steps this long;
/// one that would show in a space behind what it joins is drawn back at most `castBackM`.
constexpr double castOnM = 4, castStepM = .05, castBackM = 1.5;

/// What stands on a slab's end is measured in columns this far apart, in steps this high.
constexpr double columnM = .1, stackM = .1;
/// Rock this much higher than the end is a step up onto the ledge that goes on there, not a stump.
constexpr double stepUpM = .3;
/// The widest stump past an end, metres.
constexpr double stumpM = 1;
/// Cleared this far over the rock's collision, and this far along the slab past it, where that is free: the
/// plates drawn on a ledge stand out over its collision, the furthest at the ledge's edge.
constexpr double platesM = .5, edgePlatesM = 1;
/// What is cleared reaches this far into the slab, so that the two are one region.
constexpr double intoSlabM = .02;

// The rock standing on one end of the line of a slab's top (landing()).
Region standingOn(const Ring& line, bool start, const std::function<bool(WorldPoint)>& rock) {
    const auto end = start ? line.front() : line.back();
    const double out = start ? -1 : 1;
    const int columns = int(std::floor((line.back().x - line.front().x) / columnM));
    // The column `k` steps past the end (inwards below 0): where it stands, and how high rock rises in it.
    const auto foot = [&](int k) -> WorldPoint {
        const double x = end.x + out * k * columnM;
        if (k >= 0) {
            return {x, end.y};
        }
        size_t s = 0;
        while (s + 2 < line.size() && line[s + 1].x < x) {
            ++s;
        }
        const auto a = line[s], b = line[s + 1];
        return {x, a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x)};
    };
    const auto height = [&](int k) {
        const auto at = foot(k);
        double h = 0;
        while (h < looseRockM - 1e-9 && rock({at.x, at.y - h - stackM / 2})) {
            h += stackM;
        }
        return h;
    };
    const auto cliff = [](double h) { return h >= looseRockM - 1e-9; };
    // Past the end: up to where the rock comes down to the end's level, or where that is further than a
    // stump reaches, to where it is no more than a step.
    int outer = 0;
    bool stump = false;
    for (int k = 1; k * columnM <= stumpM + 1e-9; ++k) {
        const double h = height(k);
        const bool step = h <= stepUpM + 1e-9;
        if (cliff(h) || (step && !stump)) {
            break;
        }
        stump = true;
        if (step && outer == 0) {
            outer = k;
        }
        if (h == 0) {
            outer = k;
            break;
        }
    }
    // Inwards, as long as the slab lies in the rock or under it: a ledge may rise over it only some way in.
    int inner = 0;
    bool loose = false, under = false;
    for (; inner <= columns; ++inner) {
        const double h = height(-inner);
        const auto at = foot(-inner);
        under = cliff(h);
        if (under || (h == 0 && !rock({at.x, at.y + stackM}))) {
            break;
        }
        loose = loose || h > 0;
    }
    if (cliff(height(0)) || (!loose && outer == 0)) {
        return {};
    }
    inner = under ? inner - 1 : std::min(columns, inner + int(std::lround(edgePlatesM / columnM)));
    // All of it to one height over the highest rock that goes: past the rock's edge, where the slab may
    // already be lower, the plates of the ledge are as high as over the rock.
    double crest = std::numeric_limits<double>::infinity();
    for (int k = -inner; k <= outer; ++k) {
        crest = std::min(crest, foot(k).y - height(k));
    }
    Ring top, bottom;
    for (int k = -inner; k <= outer; ++k) {
        const auto at = foot(k);
        double h = height(k);
        while (at.y - h > crest - platesM + 1e-9 && !rock({at.x, at.y - h - stackM / 2})) {
            h += stackM;
        }
        top.push_back({at.x, at.y - h});
        bottom.push_back({at.x, at.y + (k <= 0 ? intoSlabM : 0)});
    }
    if (top.size() < 2) {
        return {};
    }
    if (start) {
        std::ranges::reverse(top);
        std::ranges::reverse(bottom);
    }
    top.insert(top.end(), bottom.rbegin(), bottom.rend());
    return geometry::combine(Region{geometry::labelled(std::move(top), 0)}, {}, BooleanOp::Union);
}
} // namespace

Ring platformLine(const Platform& platform) {
    Ring line;
    for (const auto p : platform.points) {
        if (line.empty() || length(minus(p, line.back())) > 1e-6) {
            line.push_back(p);
        }
    }
    if (line.size() >= 2 && line.front().x > line.back().x) {
        std::ranges::reverse(line);
    }
    return line;
}

Region slabUnder(std::span<const WorldPoint> top, double thickness) {
    if (top.size() < 2) {
        return {};
    }
    const auto bottom = undersideOf(top, thickness);
    return geometry::combine(Region{geometry::labelled(slabRing(top, bottom), 0)}, {}, BooleanOp::Union);
}

PlatformShape platformShape(const Platform& platform, size_t owner,
                            const std::function<bool(WorldPoint)>& reaches) {
    PlatformShape shape;
    auto top = platformLine(platform);
    const size_t n = top.size();
    if (n < 2) {
        return shape;
    }
    const double d = platform.thicknessM;
    const auto first = unit(minus(top[1], top[0])), last = unit(minus(top[n - 1], top[n - 2]));
    const auto joins = [&](WorldPoint end, WorldPoint out, WorldPoint down) {
        return std::ranges::any_of(std::array{.1, .5, .9}, [&](double share) {
            return reaches(plus(plus(end, times(out, endProbeM)), times(down, share * d)));
        });
    };
    shape.joinedStart = joins(top.front(), times(first, -1), downward(first));
    shape.joinedEnd = joins(top.back(), last, downward(last));
    shape.top = top;
    // A joined end is drawn on into what it joins, but only as far as the whole of it still lies there:
    // through something thin that it meets at a slant (a ramp from a deck, the next slab of a path that
    // bends), a corner of it would show on the far side. Where no part of the way keeps it inside, it is
    // drawn on the least, or not at all where it lies in what it joins as it is.
    const auto drawnOn = [&](WorldPoint end, WorldPoint out, WorldPoint down) {
        const double most = std::min(joinShare * d, joinDepthM);
        const auto within = [&](double into, std::initializer_list<double> shares) {
            const auto at = plus(end, times(out, into));
            return std::ranges::all_of(
                shares, [&](double share) { return reaches(plus(at, times(down, share * d))); });
        };
        double into = most;
        for (; into > 1.5 * joinStepM; into -= joinStepM) {
            if (within(into, {0., .5, 1.})) {
                return plus(end, times(out, into));
            }
        }
        // Nowhere whole. An end drawn up to a top from below already lies in what it joins, all but its
        // upper corner: drawn on at all, that corner would come through the top.
        return plus(end, times(out, within(0, {.5, 1.}) ? 0. : into));
    };
    if (shape.joinedStart) {
        top.front() = drawnOn(top.front(), times(first, -1), downward(first));
    }
    if (shape.joinedEnd) {
        top.back() = drawnOn(top.back(), last, downward(last));
    }
    shape.joined = top;
    shape.bottom = undersideOf(top, d);
    shape.slab =
        geometry::combine(Region{geometry::labelled(slabRing(top, shape.bottom), 0)}, {}, BooleanOp::Union);
    shape.box = boundsOf(shape.slab);
    shape.cast = castSlab(top, d, platform.endRoundingM, shape.joinedStart, shape.joinedEnd, owner);
    return shape;
}

Landing landing(const PlatformShape& shape, const std::function<bool(WorldPoint)>& rock) {
    Landing found;
    if (shape.top.size() < 2) {
        return found;
    }
    const auto add = [](Region& to, const Region& what) { to.insert(to.end(), what.begin(), what.end()); };
    for (const bool start : {true, false}) {
        if (start ? shape.joinedStart : shape.joinedEnd) {
            add(found.exact, standingOn(shape.top, start, rock));
            add(found.cast, standingOn(shape.joined, start, rock));
        }
    }
    return found;
}

Region castInto(const PlatformShape& shape, const Platform& platform, size_t owner, const Region& mass,
                const Region& open) {
    const size_t n = shape.joined.size();
    if (n < 2 || mass.empty() || (!shape.joinedStart && !shape.joinedEnd)) {
        return shape.cast;
    }
    const double d = platform.thicknessM;
    const auto inMass = [&](WorldPoint p) { return geometry::covers(mass, p); };
    const auto isOpen = [&](WorldPoint p) { return geometry::covers(open, p); };
    auto top = shape.joined;
    bool moved = false;
    Region fill;
    for (const bool start : {true, false}) {
        if (!(start ? shape.joinedStart : shape.joinedEnd)) {
            continue;
        }
        const auto along = start ? unit(minus(top[1], top[0])) : unit(minus(top[n - 1], top[n - 2]));
        const auto out = start ? times(along, -1) : along, down = downward(along);
        const auto end = start ? top.front() : top.back();
        // The end's section, from the top square down through the slab.
        const auto section = [&](WorldPoint at, const auto& test) {
            return std::ranges::all_of(std::array{0., .25, .5, .75, 1.},
                                       [&](double s) { return test(plus(at, times(down, s * d))); });
        };
        const auto clear = [&](WorldPoint at) {
            return section(at, [&](WorldPoint p) { return !isOpen(p); });
        };
        // The end moved along the slab, on (`way` 1) or back, to the nearest place within `most` where the
        // whole of it lies in the structure; on, never across a space that stays free.
        const auto moveEnd = [&](double way, double most) {
            for (double by = castStepM; by <= most + 1e-9; by += castStepM) {
                const auto at = plus(end, times(out, way * by));
                if (way > 0 && !clear(at)) {
                    return false;
                }
                if (section(at, inMass)) {
                    (start ? top.front() : top.back()) = at;
                    moved = true;
                    return true;
                }
            }
            return false;
        };
        if (!section(end, inMass)) {
            if (!clear(end)) {
                // What it joins is cast thinner there than it is drawn (a wall that bulges outwards), and
                // the end would show in the space behind it: it stops where it lies in the structure.
                moveEnd(-1, castBackM);
            } else {
                moveEnd(1, castOnM);
            }
        }
        // Under the drawn end, where the structure is rounded away below the slab (a rounded corner the
        // slab leaves from), the notch is filled up to the line square down from the drawn end, never into
        // a space that stays free: the slab joins the structure first and only its joint is rounded, never
        // a corner and a joint one after the other.
        const auto foot = plus(start ? shape.top.front() : shape.top.back(), times(down, d));
        const auto below = [&](double t) { return plus(foot, times(down, t)); };
        if (inMass(below(castStepM))) {
            continue;
        }
        double deep = castStepM, wide = castStepM;
        while (deep <= castOnM && !inMass(below(deep))) {
            deep += castStepM;
        }
        while (wide <= castOnM && !inMass(plus(below(castStepM), times(out, wide)))) {
            wide += castStepM;
        }
        if (deep > castOnM || wide > castOnM) {
            continue;
        }
        const auto into = times(out, wide + castStepM), up = times(down, -castStepM);
        const auto block =
            geometry::combine(Region{geometry::labelled({plus(foot, up), below(deep), plus(below(deep), into),
                                                         plus(plus(foot, up), into)},
                                                        sectionLabel(false, false, owner))},
                              {}, BooleanOp::Union);
        auto kept = open.empty() ? block : geometry::combine(block, open, BooleanOp::Difference);
        fill.insert(fill.end(), kept.begin(), kept.end());
    }
    auto cast = moved ? castSlab(top, d, platform.endRoundingM, shape.joinedStart, shape.joinedEnd, owner)
                      : shape.cast;
    if (!fill.empty()) {
        // The joint between the slab and what fills the notch is rounded as a joint with the structure is.
        double shortest = std::numeric_limits<double>::infinity();
        for (size_t k = 0; k + 1 < shape.top.size(); ++k) {
            shortest = std::min(shortest, length(minus(shape.top[k + 1], shape.top[k])));
        }
        const double joint = std::min(platform.jointRadiusM, shortest / 2);
        cast = geometry::combine(cast, fill, BooleanOp::Union);
        fillet(cast, [&](std::uint32_t in, std::uint32_t out, double) {
            return (in | out) & floorBit ? 0. : joint;
        });
    }
    return cast;
}

} // namespace detail
} // namespace prkos::buildings
