#include "platforms.hpp"
#include "casting.hpp"
#include "prkos/geometry/contours.hpp"
#include <algorithm>
#include <array>
#include <cmath>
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
/// A joined end is drawn on this share of the slab's thickness into what it joins, at most `joinDepthM`.
constexpr double joinShare = .5, joinDepthM = .25;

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

/// A joined end of a slab's cast runs on into the cast of what it joins at most this far, in steps this long.
constexpr double castOnM = 4, castStepM = .05;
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
    const double into = std::min(joinShare * d, joinDepthM);
    if (shape.joinedStart) {
        top.front() = plus(top.front(), times(first, -into));
    }
    if (shape.joinedEnd) {
        top.back() = plus(top.back(), times(last, into));
    }
    shape.joined = top;
    shape.bottom = undersideOf(top, d);
    shape.slab =
        geometry::combine(Region{geometry::labelled(slabRing(top, shape.bottom), 0)}, {}, BooleanOp::Union);
    shape.box = boundsOf(shape.slab);
    shape.cast = castSlab(top, d, platform.endRoundingM, shape.joinedStart, shape.joinedEnd, owner);
    return shape;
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
        if (!section(end, inMass)) {
            for (double on = castStepM; on <= castOnM + 1e-9; on += castStepM) {
                const auto at = plus(end, times(out, on));
                if (!section(at, [&](WorldPoint p) { return !isOpen(p); })) {
                    break; // never across a space that stays free
                }
                if (section(at, inMass)) {
                    (start ? top.front() : top.back()) = at;
                    moved = true;
                    break;
                }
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
