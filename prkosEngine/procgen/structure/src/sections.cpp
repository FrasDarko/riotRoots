#include "prkos/procgen/structure/sections.hpp"
#include "prkos/core/localSeed.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>

namespace prkos::organic {
namespace {
Part member(Id id, std::string kind, Ring outline, const Ring& spine, std::vector<Ring> holes = {}) {
    Part part{std::move(id), std::move(kind), std::move(outline), std::move(holes), {}, {}};
    // Carry cumulative distance along the original spine for physical material registration.
    double length = 0;
    for (auto point : spine) {
        if (!part.guide.empty()) {
            const auto prev = part.guide.back();
            length += std::hypot(point.x - prev.x, point.y - prev.y);
        }
        part.guide.push_back({point, length});
    }
    return part;
}
double radius(double height) {
    return clampValue(.36 + height * .017, .38, .70);
}
bool crosses(WorldPoint a, WorldPoint b, Bounds box) {
    double low = 0, high = 1;
    // Intersect the segment's parameter interval with both rectangular slabs. Treat a nearly
    // parallel edge as stationary along this axis to avoid unstable division.
    auto clip = [&](double value, double delta, double lower, double upper) {
        if (std::abs(delta) < 1e-12) {
            return value >= lower && value <= upper;
        }
        const double first = (lower - value) / delta, last = (upper - value) / delta;
        low = std::max(low, std::min(first, last));
        high = std::min(high, std::max(first, last));
        return low <= high;
    };
    return clip(a.x, b.x - a.x, box.left, box.right) && clip(a.y, b.y - a.y, box.top, box.bottom);
}
bool clears(WorldPoint q, const Ring& side) {
    for (size_t i = 1; i < side.size(); ++i) {
        const auto a = side[i - 1], b = side[i];
        const double dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
        const double t = clampValue(((q.x - a.x) * dx + (q.y - a.y) * dy) / (len2 == 0 ? 1 : len2), 0, 1);
        if (std::hypot(q.x - a.x - t * dx, q.y - a.y - t * dy) < .13) {
            return false;
        }
    }
    return true;
}
} // namespace
double profile(const Path& path, double x) {
    return sampleSurface(path.points, clampValue(x, path.points.front().x, path.points.back().x)).value();
}
Part girder(const Path& path) {
    Ring outline, spine;
    for (auto p : path.points) {
        outline.push_back({p.x, p.y + .035});
        spine.push_back({p.x, p.y + .23});
    }
    for (auto it = path.points.rbegin(); it != path.points.rend(); ++it) {
        outline.push_back({it->x, it->y + .43});
    }
    return member(u"deck/" + path.id, "girder", std::move(outline), spine);
}
Part column(const Mount& anchor, double top) {
    const auto foot = anchor.position;
    const double height = foot.y - top, half = radius(height), baseHeight = std::min(height * .46, 2.05);
    // The shaft widens mildly along its height. A separate power profile flares only its final
    // 46 percent (at most 2.05 m), keeping the foot broad without inflating the upper column.
    auto width = [&](double y) {
        const double t = (y - top) / height, end = clampValue((y - foot.y + baseHeight) / baseHeight, 0, 1);
        return half * (.86 + .14 * t + (1.45 + std::min(.95, height * .055)) * std::pow(end, 2.2));
    };
    Ring outline;
    for (int side : {-1, 1}) {
        for (int i = 0; i <= 40; ++i) {
            const double t = (side < 0 ? i : 40 - i) / 40.0, y = top + height * t;
            outline.push_back({foot.x + side * width(y), y});
        }
    }
    // Search upward in 5 cm increments for room beside the load-carrying core. A small foot
    // remains solid; a sufficiently tall one gets matching apertures above its sole.
    const double sole = foot.y - .25, core = half * .85;
    double upper = sole;
    while (upper > top + .3 && width(upper - .05) - core > .48) {
        upper -= .05;
    }
    std::vector<Ring> holes;
    if (sole - upper > .48) {
        for (int sign : {-1, 1}) {
            Ring ring;
            for (int i = 0; i < 48; ++i) {
                const double angle = 2 * std::numbers::pi * i / 48,
                             y = upper + (sole - upper) * (.5 - .5 * std::cos(angle));
                const double outer = width(y) - .19, inner = core + .13;
                ring.push_back(
                    {foot.x + sign * ((inner + outer) / 2 + (outer - inner) * .47 * std::sin(angle)), y});
            }
            holes.push_back(std::move(ring));
        }
    }
    return member(u"trunk/" + anchor.id, "trunk", std::move(outline), {foot, {foot.x, top}},
                  std::move(holes));
}
Part shoulder(const Path& path, const Mount& anchor, double tip, double drop, bool arch, double entropy,
              double commonNeck, bool sideFace) {
    const auto foot = anchor.position;
    const double direction = tip > foot.x ? 1 : -1, half = radius(foot.y - profile(path, foot.x));
    const double start = sideFace ? foot.x
                                  : foot.x + direction * std::min(half * .88, std::abs(tip - foot.x) * .22),
                 delta = tip - start, reach = std::abs(delta);
    auto datum = [&](double x) { return profile(path, x) + .285; };
    const double offset = std::max({path.points.front().x - foot.x, foot.x - path.points.back().x, 0.0});
    const double neck = sideFace          ? 0.
                        : commonNeck != 0 ? commonNeck
                                          : drop * .34 * clampValue(offset / std::max(1., reach * .5), 0, 1);
    const double throat =
        std::min(std::abs(tip - foot.x) * .85, std::max(1., std::min(3.4, (foot.y - datum(foot.x)) * .48)));
    // Blend neck displacement back to the deck with zero endpoint slopes. The lower web follows
    // a different power curve so it thickens toward the root while thinning toward the seat.
    auto upperAt = [&](double x) {
        const double t = clampValue(std::abs(x - foot.x) / throat, 0, 1);
        return datum(x) + neck * ((1 - t) * (1 - t)) * (1 + 2 * t);
    };
    struct Slice {
        double x, upper, lower;
    };
    auto section = [&](double u) {
        const double x = start + u * delta;
        return Slice{x, upperAt(x), datum(x) + .115 + drop * std::pow(1 - std::sqrt(u), 1.55)};
    };
    // Include deck breakpoints as well as the quadratically spaced web samples.
    std::set<double> stops;
    for (int i = 0; i <= 44; ++i) {
        const double t = i / 44.;
        stops.insert(t * t);
    }
    for (auto point : path.points) {
        const double u = (point.x - start) / delta;
        if (u > 0 && u < 1) {
            stops.insert(u);
        }
    }
    Ring upper, lower, spine;
    for (double u : stops) {
        auto s = section(u);
        upper.push_back({s.x, s.upper});
        lower.push_back({s.x, s.lower});
        spine.push_back({s.x, (s.upper + s.lower) / 2});
    }
    // Stop opening the web once two 17 cm rims and 22 cm of clear height no longer fit.
    constexpr double rim = .17;
    const double begin = std::max(.085, (radius(foot.y - datum(start)) + .27) / reach);
    double end = begin;
    for (double u = begin; u < .86; u += .015) {
        const auto s = section(u);
        if (s.lower - s.upper < 2 * rim + .22) {
            break;
        }
        end = u;
    }
    std::vector<Ring> holes;
    // A candidate opening must clear both sampled edges over its entire boundary. Reject it
    // as a unit if any point approaches an edge within 13 cm.
    auto aperture = [&](double left, double right) {
        if ((right - left) * reach < .78) {
            return;
        }
        Ring ring;
        for (int i = 0; i < 48; ++i) {
            const double angle = 2 * std::numbers::pi * i / 48;
            const auto s = section(left + (right - left) * (.5 - .5 * std::cos(angle)));
            WorldPoint q{s.x,
                         (s.upper + s.lower) / 2 + std::sin(angle) * ((s.lower - s.upper) / 2 - rim) * .88};
            if (!clears(q, upper) || !clears(q, lower)) {
                return;
            }
            ring.push_back(q);
        }
        holes.push_back(std::move(ring));
    };
    if ((end - begin) * reach > 3.4 && entropy > .40) {
        const double split = begin + (end - begin) * .54;
        aperture(begin, split - .17 / reach);
        aperture(split + .17 / reach, end);
    } else {
        aperture(begin, end);
    }
    Ring outline;
    // Extend the material behind the root to make a positive-area join with the shaft.
    const double back = foot.x - direction * (sideFace ? .06 : half * .48);
    for (int i = 0; i < 12; ++i) {
        const double x = back + (start - back) * i / 12;
        outline.push_back({x, upperAt(x)});
    }
    outline.insert(outline.end(), upper.begin(), upper.end());
    outline.insert(outline.end(), lower.rbegin(), lower.rend());
    outline.push_back({back, lower.front().y - .12});
    if (!sideFace) {
        spine.insert(spine.begin(), {foot.x, (upperAt(foot.x) + lower.front().y) / 2});
    }
    Part result = member(compositeId({path.id, anchor.id, tip < start ? u"left" : u"right"}),
                         arch ? "arch" : "branch", std::move(outline), spine, std::move(holes));
    result.neckY = upperAt(foot.x);
    return result;
}
bool blocked(const Ring& outline, std::span<const Bounds> boxes) {
    // Test the exterior, including blend reach and one grid step. Center parity catches a box
    // enclosed by a casting even when none of the casting edges cross the rectangle.
    constexpr double padding = gridStep + .17;
    for (const auto box : boxes) {
        const Bounds padded{box.left - padding, box.right + padding, box.top - padding, box.bottom + padding};
        const double x = (box.left + box.right) / 2, y = (box.top + box.bottom) / 2;
        bool inside = false;
        for (size_t i = 0; i < outline.size(); ++i) {
            const auto a = outline[i], b = outline[(i + 1) % outline.size()];
            if (crosses(a, b, padded)) {
                return true;
            }
            if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x) {
                inside = !inside;
            }
        }
        if (inside) {
            return true;
        }
    }
    return false;
}
} // namespace prkos::organic
