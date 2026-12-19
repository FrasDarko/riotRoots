#include "prkos/procgen/buildings/terrainCut.hpp"
#include "casting.hpp"
#include "prkos/geometry/polygonBooleans.hpp"
#include <algorithm>
#include <cmath>

namespace prkos::buildings {
namespace {
using detail::dot;
using detail::length;
using detail::minus;
using detail::plus;
using detail::times;

/// A window of the field's grid: texels [i0, i0 + w) x [j0, j0 + h).
struct Window {
    int i0{}, j0{}, w{}, h{};
};
struct Grid {
    WorldPoint origin;
    double perMetre;
    int w, h;
    double x(int i) const {
        return origin.x + i / perMetre;
    }
    double y(int j) const {
        return origin.y + j / perMetre;
    }
    Window window(const Bounds& b, double margin) const {
        const int i0 = std::max(0, int(std::floor((b.left - margin - origin.x) * perMetre)));
        const int j0 = std::max(0, int(std::floor((b.top - margin - origin.y) * perMetre)));
        const int i1 = std::min(w - 1, int(std::ceil((b.right + margin - origin.x) * perMetre)));
        const int j1 = std::min(h - 1, int(std::ceil((b.bottom + margin - origin.y) * perMetre)));
        return {i0, j0, std::max(0, i1 - i0 + 1), std::max(0, j1 - j0 + 1)};
    }
};
Bounds boundsOf(std::span<const Ring> rings) {
    Bounds b{0, 0, 0, 0};
    bool first = true;
    for (const auto& ring : rings) {
        for (const auto p : ring) {
            b = first ? Bounds{p.x, p.x, p.y, p.y}
                      : Bounds{std::min(b.left, p.x), std::max(b.right, p.x), std::min(b.top, p.y),
                               std::max(b.bottom, p.y)};
            first = false;
        }
    }
    return b;
}
Ring boxRing(const Bounds& b) {
    return {{b.left, b.top}, {b.right, b.top}, {b.right, b.bottom}, {b.left, b.bottom}};
}
/// Calls `fill(i, j)` for every texel of the window whose centre the rings wind round (non-zero).
template <class Fill> void scan(const Grid& g, const Window& w, std::span<const Ring> rings, Fill&& fill) {
    std::vector<std::pair<double, int>> crossings;
    for (int j = w.j0; j < w.j0 + w.h; ++j) {
        const double y = g.y(j);
        crossings.clear();
        for (const auto& ring : rings) {
            for (size_t k = 0; k < ring.size(); ++k) {
                const auto a = ring[k], b = ring[(k + 1) % ring.size()];
                if ((a.y <= y) != (b.y <= y)) {
                    crossings.emplace_back(a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x), b.y > a.y ? 1 : -1);
                }
            }
        }
        std::ranges::sort(crossings);
        int winding = 0;
        for (size_t k = 0; k + 1 < crossings.size(); ++k) {
            winding += crossings[k].second;
            if (winding == 0) {
                continue;
            }
            const int from = std::max(w.i0, int(std::ceil((crossings[k].first - g.origin.x) * g.perMetre)));
            const int to = std::min(w.i0 + w.w - 1,
                                    int(std::ceil((crossings[k + 1].first - g.origin.x) * g.perMetre)) - 1);
            for (int i = from; i <= to; ++i) {
                fill(i, j);
            }
        }
    }
}
/// The distance from every texel of the window to the nearest edge of the rings (or with `open`, of the
/// lines), up to `band`.
void edgeDistance(const Grid& g, const Window& w, std::span<const Ring> rings, double band,
                  std::vector<float>& d, bool open = false) {
    for (const auto& ring : rings) {
        for (size_t k = 0; k + (open ? 1 : 0) < ring.size(); ++k) {
            const auto a = ring[k], b = ring[(k + 1) % ring.size()];
            const auto e = minus(b, a);
            const double squared = dot(e, e);
            const auto near = g.window(
                {std::min(a.x, b.x), std::max(a.x, b.x), std::min(a.y, b.y), std::max(a.y, b.y)}, band);
            for (int j = std::max(near.j0, w.j0); j < std::min(near.j0 + near.h, w.j0 + w.h); ++j) {
                for (int i = std::max(near.i0, w.i0); i < std::min(near.i0 + near.w, w.i0 + w.w); ++i) {
                    const WorldPoint p{g.x(i), g.y(j)};
                    const double t = squared > 0 ? std::clamp(dot(minus(p, a), e) / squared, 0., 1.) : 0.;
                    const double dist = length(minus(p, plus(a, times(e, t))));
                    auto& here = d[size_t(j - w.j0) * size_t(w.w) + size_t(i - w.i0)];
                    here = std::min(here, float(dist));
                }
            }
        }
    }
}
} // namespace

double CutField::distanceAt(WorldPoint p) const {
    const double u = (p.x - origin.x) * perMetre, v = (p.y - origin.y) * perMetre;
    if (empty() || u < 0 || v < 0 || u > width - 1 || v > height - 1) {
        return bandM;
    }
    const auto at = [&](double x, double y) {
        const int i = std::min(int(x), width - 1), j = std::min(int(y), height - 1);
        return double(distance[size_t(j) * size_t(width) + size_t(i)]);
    };
    const double i = std::floor(u), j = std::floor(v), fu = u - i, fv = v - j;
    return (at(i, j) * (1 - fu) + at(i + 1, j) * fu) * (1 - fv) +
           (at(i, j + 1) * (1 - fu) + at(i + 1, j + 1) * fu) * fv;
}

CutField cutField(std::span<const Building> buildings, const Style& style, double finestPerMetre,
                  size_t maxTexels) {
    CutField field;
    field.bandM = std::max(.3, style.contactM + clearM + .1);
    // Each building's envelope as one region, so that the cut never leaves it; the spaces it keeps free.
    struct Taken {
        std::vector<Ring> envelope, free;
        Bounds box{};
        const Building* building{};
    };
    std::vector<Taken> taken;
    for (const auto& building : buildings) {
        if (building.cut.empty()) {
            continue;
        }
        std::vector<geometry::LabelledRing> parts;
        for (const auto& part : building.cut) {
            for (const auto& ring : part.rings) {
                if (ring.size() >= 3) {
                    parts.push_back(geometry::labelled(ring, 0));
                }
            }
        }
        Taken t;
        for (auto& r : geometry::combine(parts, {}, geometry::BooleanOp::Union)) {
            t.envelope.push_back(std::move(r.ring));
        }
        if (t.envelope.empty()) {
            continue;
        }
        for (const auto& hollow : building.hollows) {
            t.free.push_back(hollow.box);
        }
        t.free.insert(t.free.end(), building.tunnelSpace.begin(), building.tunnelSpace.end());
        for (const auto& c : building.openings) {
            if (!c.opening.closed) {
                t.free.push_back(boxRing(c.box));
            }
        }
        t.box = boundsOf(t.envelope);
        t.building = &building;
        taken.push_back(std::move(t));
    }
    if (taken.empty()) {
        return field;
    }
    Bounds all = taken.front().box;
    for (const auto& t : taken) {
        all = {std::min(all.left, t.box.left), std::max(all.right, t.box.right), std::min(all.top, t.box.top),
               std::max(all.bottom, t.box.bottom)};
    }
    const double margin = field.bandM + .1;
    all = {all.left - margin, all.right + margin, all.top - margin, all.bottom + margin};
    const double area = (all.right - all.left) * (all.bottom - all.top);
    field.perMetre = std::min(finestPerMetre, std::sqrt(double(maxTexels) / std::max(area, 1e-9)));
    field.origin = {all.left, all.top};
    field.width = int(std::ceil((all.right - all.left) * field.perMetre)) + 1;
    field.height = int(std::ceil((all.bottom - all.top) * field.perMetre)) + 1;
    const size_t texels = size_t(field.width) * size_t(field.height);
    field.distance.assign(texels, float(field.bandM));
    field.envelope.assign(texels, float(field.bandM));
    field.depth.assign(texels, 0.f);
    const Grid grid{field.origin, field.perMetre, field.width, field.height};
    const float band = float(field.bandM);
    for (const auto& t : taken) {
        const auto w = grid.window(t.box, margin);
        if (w.w == 0 || w.h == 0) {
            continue;
        }
        const size_t n = size_t(w.w) * size_t(w.h);
        const auto index = [&](int i, int j) { return size_t(j - w.j0) * size_t(w.w) + size_t(i - w.i0); };
        std::vector<std::uint8_t> inEnvelope(n, 0), inFree(n, 0), inPart(n, 0);
        std::vector<float> toEnvelope(n, band), toFree(n, band), toPart(n, band);
        scan(grid, w, t.envelope, [&](int i, int j) { inEnvelope[index(i, j)] = 1; });
        scan(grid, w, t.free, [&](int i, int j) { inFree[index(i, j)] = 1; });
        edgeDistance(grid, w, t.envelope, field.bandM, toEnvelope);
        edgeDistance(grid, w, t.free, field.bandM, toFree);
        // Each part less its own contact, so that a thin slab keeps a thin one: the least of them. Only
        // along the stretches of its edge that the rock lies against (CutPart::covered); along the rest it
        // is cut right up to the edge.
        std::vector<float> eroded(n, band), toCovered(n, band);
        for (const auto& part : t.building->cut) {
            std::ranges::fill(inPart, std::uint8_t{0});
            std::ranges::fill(toPart, band);
            scan(grid, w, part.rings, [&](int i, int j) {
                inPart[index(i, j)] = 1;
                auto& back = field.depth[size_t(j) * size_t(field.width) + size_t(i)];
                back = std::max(back, float(part.depthM));
            });
            edgeDistance(grid, w, part.rings, field.bandM, toPart);
            const auto& toContact = part.covered ? toCovered : toPart;
            if (part.covered) {
                std::ranges::fill(toCovered, band);
                edgeDistance(grid, w, *part.covered, field.bandM, toCovered, true);
            }
            const auto contact = float(part.contactM);
            for (size_t k = 0; k < n; ++k) {
                eroded[k] = std::min(eroded[k], inPart[k] ? -std::min(toContact[k] - contact, toPart[k])
                                                          : std::min(toContact[k] + contact, toPart[k]));
            }
        }
        for (int j = w.j0; j < w.j0 + w.h; ++j) {
            for (int i = w.i0; i < w.i0 + w.w; ++i) {
                const size_t k = index(i, j);
                const float envelope = inEnvelope[k] ? -toEnvelope[k] : toEnvelope[k];
                const float free = inFree[k] ? -toFree[k] : toFree[k];
                // The envelope less the contact, but no less than the free spaces and a little round them;
                // never outside the envelope.
                const float cut = std::max(std::min(eroded[k], free - float(clearM)), envelope);
                const size_t at = size_t(j) * size_t(field.width) + size_t(i);
                field.distance[at] = std::clamp(std::min(field.distance[at], cut), -band, band);
                field.envelope[at] = std::clamp(std::min(field.envelope[at], envelope), -band, band);
            }
        }
    }
    return field;
}
} // namespace prkos::buildings
