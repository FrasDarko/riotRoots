#include "prkos/rhizome/sense.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace prkos::rhizome {
namespace {
constexpr double far = std::numeric_limits<double>::infinity();

Vec2 wide(const std::array<float, 2>& v) {
    return {v[0], v[1]};
}
/// The part of a direction along the surface, of length 1, or nothing.
Vec3 within(Vec3 d, Vec3 normal) {
    d = d - normal * math::dot(d, normal);
    const double l = math::length(d);
    return l > 1e-9 ? d * (1 / l) : Vec3{};
}

void onPlane(const Shape& shape, const Patch& patch, Vec2 uv, double reachM, bool innerOnly, Sense& out) {
    const auto& plane = shape.planes[patch.data];
    double nearest = reachM;
    Vec2 at{}, along{};
    const auto cellAt = [&](double v, float low, std::uint32_t count) {
        return std::clamp(int(std::floor((v - low) / plane.cell)), 0, int(count) - 1);
    };
    const int x0 = cellAt(uv.x - reachM, plane.left, plane.columns),
              x1 = cellAt(uv.x + reachM, plane.left, plane.columns),
              y0 = cellAt(uv.y - reachM, plane.low, plane.rows),
              y1 = cellAt(uv.y + reachM, plane.low, plane.rows);
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const auto bin = plane.bins + std::uint32_t(y) * plane.columns + std::uint32_t(x);
            for (auto k = shape.bins[bin]; k < shape.bins[bin + 1]; ++k) {
                const auto& border = shape.borders[patch.border + shape.binEdges[k]];
                const int fold = border.portal != none ? shape.portals[border.portal].fold : 0;
                if (innerOnly && fold <= 0) {
                    continue;
                }
                const auto a = wide(border.a), e = wide(border.b) - a;
                const double share =
                    std::clamp(math::dot(uv - a, e) / std::max(math::dot(e, e), 1e-18), 0., 1.);
                const auto q = a + e * share;
                const double off = math::length(q - uv);
                if (off < nearest) {
                    nearest = off;
                    at = q;
                    along = e;
                    out.fold = fold;
                    out.edge = true;
                    out.border = patch.border + shape.binEdges[k];
                }
            }
        }
    }
    if (out.edge) {
        out.edgeM = nearest;
        out.edgeAlong = math::normalized(plane.u * along.x + plane.v * along.y);
        out.edgeToward = within(plane.u * (at.x - uv.x) + plane.v * (at.y - uv.y), out.normal);
    }
}

void onSweep(const Shape& shape, std::uint32_t patchIndex, Vec2 uv, double reachM, bool innerOnly,
             Sense& out) {
    const auto& patch = shape.patches[patchIndex];
    const auto& sweep = shape.sweeps[patch.data];
    const auto here = evaluate(shape, patchIndex, 0, uv);
    out.axis = true;
    out.axisAlong = math::normalized(here.du);
    out.axisShare = sweep.tube || patch.role == Role::Frame ? 1 : .5;
    out.closed = sweep.tube;
    if (sweep.tube) {
        auto last = evaluate(shape, patchIndex, 0, {uv.x, 0}).at;
        for (std::uint32_t j = 1; j <= sweep.lanes(); ++j) {
            const auto next = evaluate(shape, patchIndex, 0, {uv.x, double(j)}).at;
            out.girthM += math::length(next - last);
            last = next;
        }
        return;
    }
    // The corners of its section, and its two sides where the surface folds as it goes on.
    out.edgeM = reachM;
    const auto offer = [&](double v, int fold, std::uint32_t border) {
        if (innerOnly && fold <= 0) {
            return;
        }
        const Vec2 to{uv.x, v};
        const double off = std::abs(v - uv.y) < 1e-9 ? 0 : lengthBetween(shape, patchIndex, 0, uv, 0, to);
        if (off < out.edgeM) {
            out.edgeM = off;
            out.edge = true;
            out.fold = fold;
            out.border = border;
            out.edgeToward = within(here.dv * (v - uv.y), out.normal);
        }
    };
    for (auto k = sweep.crease; k < sweep.crease + sweep.creases; ++k) {
        const auto& crease = shape.creases[k];
        offer((crease.from + crease.to) / 2, crease.inner ? 1 : -1, none);
    }
    const auto step = std::min(std::uint32_t(std::max(0., uv.x)), sweep.steps() - 1);
    for (const bool high : {false, true}) {
        const auto edge = high ? ShapeBuilder::edgeAtHigh(sweep, step) : ShapeBuilder::edgeAtLow(sweep, step);
        const auto& border = shape.borders[patch.border + edge];
        const int fold = border.portal != none ? shape.portals[border.portal].fold : 0;
        if (border.twin == none || fold != 0) {
            offer(high ? sweep.lanes() : 0, fold, patch.border + edge);
        }
    }
    if (out.edge) {
        out.edgeAlong = out.axisAlong;
    } else {
        out.edgeM = 0;
    }
}
} // namespace

Sense sense(const Surfaces& surfaces, const SurfaceRef& at, double reachM, bool innerOnly) {
    Sense out;
    const auto here = evaluate(surfaces, at);
    if (!here.valid) {
        return out;
    }
    out.at = here.at;
    out.normal = here.normal;
    const auto& shape = surfaces.shape(at.instance);
    const auto& patch = shape.patches[at.patch];
    if (patch.kind == PatchKind::Plane) {
        onPlane(shape, patch, at.uv, std::min(reachM, far), innerOnly, out);
    } else if (patch.kind == PatchKind::Sweep) {
        onSweep(shape, at.patch, at.uv, reachM, innerOnly, out);
    }
    return out;
}
} // namespace prkos::rhizome
