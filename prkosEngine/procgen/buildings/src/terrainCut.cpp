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

/// A window of the lattice: texels [i0, i0 + w) x [j0, j0 + h).
struct Window {
    int i0{}, j0{}, w{}, h{};
};
/// The level's lattice at one spacing: texel (i, j) lies at (i, j) / perMetre, wherever the buildings are,
/// so that a building samples the same texels whatever the others do.
struct Grid {
    double perMetre;
    double x(int i) const {
        return i / perMetre;
    }
    double y(int j) const {
        return j / perMetre;
    }
    Window window(const Bounds& b, double margin) const {
        const int i0 = int(std::floor((b.left - margin) * perMetre));
        const int j0 = int(std::floor((b.top - margin) * perMetre));
        const int i1 = int(std::ceil((b.right + margin) * perMetre));
        const int j1 = int(std::ceil((b.bottom + margin) * perMetre));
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
            const int from = std::max(w.i0, int(std::ceil(crossings[k].first * g.perMetre)));
            const int to = std::min(w.i0 + w.w - 1, int(std::ceil(crossings[k + 1].first * g.perMetre)) - 1);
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
                    const auto off = minus(p, plus(a, times(e, t)));
                    auto& here = d[size_t(j - w.j0) * size_t(w.w) + size_t(i - w.i0)];
                    // The exact length only where it can be the least: one that is surely larger as a float
                    // than the distance kept changes nothing (both differ from the true length by far less).
                    const double kept = double(here) * (1 + 1e-6);
                    if (dot(off, off) > kept * kept) {
                        continue;
                    }
                    here = std::min(here, float(length(off)));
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

namespace {
/// The band round a cut's edge where the field's distances are exact, metres.
double bandOf(const Style& style) {
    return std::max(.3, style.contactM + clearM + .1);
}
/// What the field reads of a building: its cut and the spaces it keeps free.
CutFieldCache::Source sourceOf(const Building& building) {
    CutFieldCache::Source source;
    source.cut = building.cut;
    for (const auto& hollow : building.hollows) {
        source.free.push_back(hollow.box);
    }
    source.free.insert(source.free.end(), building.tunnelSpace.begin(), building.tunnelSpace.end());
    for (const auto& c : building.openings) {
        if (!c.opening.closed) {
            source.free.push_back(boxRing(c.box));
        }
    }
    return source;
}
} // namespace

/// A building's share of the field: its envelope as one region, so that the cut never leaves it, and what
/// it writes into its window of the field's grid.
struct CutFieldCache::Taken {
    std::vector<Ring> envelope;
    Bounds box{};
    int i0{}, j0{}, w{}, h{}; ///< Its window of texels: [i0, i0 + w) x [j0, j0 + h).
    double perMetre{};        ///< Of the lattice `cut`, `edge` and `depth` were sampled on; 0: not yet.
    std::vector<float> cut, edge, depth; ///< Per texel of the window, not yet clamped to the band.
};

namespace {
/// The building's envelope as one region; none when it cuts nothing.
std::vector<Ring> envelopeOf(const CutFieldCache::Source& source) {
    std::vector<geometry::LabelledRing> parts;
    for (const auto& part : source.cut) {
        for (const auto& ring : part.rings) {
            if (ring.size() >= 3) {
                parts.push_back(geometry::labelled(ring, 0));
            }
        }
    }
    std::vector<Ring> envelope;
    for (auto& r : geometry::combine(parts, {}, geometry::BooleanOp::Union)) {
        envelope.push_back(std::move(r.ring));
    }
    return envelope;
}
/// Samples a building's share on the lattice: the cut, the edge of the envelope and the depth in its window.
void sample(const CutFieldCache::Source& source, CutFieldCache::Taken& t, const Grid& grid, double bandM,
            double margin) {
    const auto w = grid.window(t.box, margin);
    t.i0 = w.i0;
    t.j0 = w.j0;
    t.w = w.w;
    t.h = w.h;
    t.perMetre = grid.perMetre;
    const size_t n = size_t(w.w) * size_t(w.h);
    const float band = float(bandM);
    t.cut.assign(n, band);
    t.edge.assign(n, band);
    t.depth.assign(n, 0.f);
    if (n == 0) {
        return;
    }
    const auto index = [&](int i, int j) { return size_t(j - w.j0) * size_t(w.w) + size_t(i - w.i0); };
    std::vector<std::uint8_t> inEnvelope(n, 0), inFree(n, 0), inPart(n, 0);
    std::vector<float> toEnvelope(n, band), toFree(n, band), toPart(n, band);
    scan(grid, w, t.envelope, [&](int i, int j) { inEnvelope[index(i, j)] = 1; });
    scan(grid, w, source.free, [&](int i, int j) { inFree[index(i, j)] = 1; });
    edgeDistance(grid, w, t.envelope, bandM, toEnvelope);
    edgeDistance(grid, w, source.free, bandM, toFree);
    // Each part less its own contact, so that a thin slab keeps a thin one: the least of them. Only along
    // the stretches of its edge that the rock lies against (CutPart::covered); along the rest it is cut right
    // up to the edge.
    std::vector<float> eroded(n, band), toCovered(n, band);
    for (const auto& part : source.cut) {
        std::ranges::fill(inPart, std::uint8_t{0});
        std::ranges::fill(toPart, band);
        scan(grid, w, part.rings, [&](int i, int j) {
            inPart[index(i, j)] = 1;
            auto& back = t.depth[index(i, j)];
            back = std::max(back, float(part.depthM));
        });
        edgeDistance(grid, w, part.rings, bandM, toPart);
        const auto& toContact = part.covered ? toCovered : toPart;
        if (part.covered) {
            std::ranges::fill(toCovered, band);
            edgeDistance(grid, w, *part.covered, bandM, toCovered, true);
        }
        const auto contact = float(part.contactM);
        for (size_t k = 0; k < n; ++k) {
            eroded[k] = std::min(eroded[k], inPart[k] ? -std::min(toContact[k] - contact, toPart[k])
                                                      : std::min(toContact[k] + contact, toPart[k]));
        }
    }
    for (size_t k = 0; k < n; ++k) {
        const float envelope = inEnvelope[k] ? -toEnvelope[k] : toEnvelope[k];
        const float free = inFree[k] ? -toFree[k] : toFree[k];
        // The envelope less the contact, but no less than the free spaces and a little round them; never
        // outside the envelope.
        t.cut[k] = std::max(std::min(eroded[k], free - float(clearM)), envelope);
        t.edge[k] = envelope;
    }
}
/// The spacing of the lattice: the finest of finest * 8 / (8 + k), k = 0, 1, ..., at which `maxTexels` hold
/// the window over `all` (and its margin). In steps, so that it stays put while the buildings change a
/// little, and with it every share sampled on it; each step is at most an eighth coarser than the last.
double spacingFor(const Bounds& all, double margin, double finest, size_t maxTexels) {
    const double area = (all.right - all.left + 2 * margin) * (all.bottom - all.top + 2 * margin);
    // No window at a finer spacing than this holds them (it spans more than the area), so begin near it.
    const double atMost = std::min(finest, std::sqrt(double(maxTexels) / std::max(area, 1e-9)));
    for (int k = std::max(0, int(std::floor(8 * finest / atMost)) - 9);; ++k) {
        const Grid grid{finest * 8 / (8 + k)};
        const auto w = grid.window(all, margin);
        if (size_t(w.w) * size_t(w.h) <= maxTexels || grid.perMetre < 1e-3) {
            return grid.perMetre;
        }
    }
}
/// The field of the buildings' shares, each sampled on the lattice already (or sampled here).
CutField assemble(std::span<CutFieldCache::Taken* const> taken,
                  std::span<const CutFieldCache::Source* const> sources, const Style& style,
                  double finestPerMetre, size_t maxTexels, size_t* sampled) {
    CutField field;
    field.bandM = bandOf(style);
    if (taken.empty()) {
        return field;
    }
    Bounds all = taken.front()->box;
    for (const auto* t : taken) {
        all = {std::min(all.left, t->box.left), std::max(all.right, t->box.right),
               std::min(all.top, t->box.top), std::max(all.bottom, t->box.bottom)};
    }
    const double margin = field.bandM + .1;
    const Grid grid{spacingFor(all, margin, finestPerMetre, maxTexels)};
    // The window over them all is that of the shares' windows together: each edge of it is one of theirs.
    const auto window = grid.window(all, margin);
    field.perMetre = grid.perMetre;
    field.origin = {grid.x(window.i0), grid.y(window.j0)};
    field.width = window.w;
    field.height = window.h;
    const size_t texels = size_t(field.width) * size_t(field.height);
    field.distance.assign(texels, float(field.bandM));
    field.envelope.assign(texels, float(field.bandM));
    field.depth.assign(texels, 0.f);
    const float band = float(field.bandM);
    for (size_t b = 0; b < taken.size(); ++b) {
        auto& t = *taken[b];
        // A share's window depends only on the lattice's spacing.
        if (t.perMetre != grid.perMetre) {
            sample(*sources[b], t, grid, field.bandM, margin);
            ++*sampled;
        }
        for (int j = t.j0; j < t.j0 + t.h; ++j) {
            for (int i = t.i0; i < t.i0 + t.w; ++i) {
                const size_t k = size_t(j - t.j0) * size_t(t.w) + size_t(i - t.i0);
                const size_t at = size_t(j - window.j0) * size_t(field.width) + size_t(i - window.i0);
                field.distance[at] = std::clamp(std::min(field.distance[at], t.cut[k]), -band, band);
                field.envelope[at] = std::clamp(std::min(field.envelope[at], t.edge[k]), -band, band);
                field.depth[at] = std::max(field.depth[at], t.depth[k]);
            }
        }
    }
    return field;
}
} // namespace

CutField cutField(std::span<const Building> buildings, const Style& style, double finestPerMetre,
                  size_t maxTexels) {
    CutFieldCache cache;
    return cache.field(buildings, style, finestPerMetre, maxTexels);
}

CutFieldCache::CutFieldCache() = default;
CutFieldCache::~CutFieldCache() = default;
CutFieldCache::CutFieldCache(CutFieldCache&&) noexcept = default;
CutFieldCache& CutFieldCache::operator=(CutFieldCache&&) noexcept = default;

CutField CutFieldCache::field(std::span<const Building> buildings, const Style& style, double finestPerMetre,
                              size_t maxTexels) {
    if (bandOf(style) != keptBand) {
        kept.clear();
        keptBand = bandOf(style);
    }
    // The share of each building that cuts the terrain: kept where one with the same cut and free spaces was
    // there the last time. Its samples stay good while the lattice's spacing does.
    std::vector<Kept> now;
    made = 0;
    for (const auto& building : buildings) {
        if (building.cut.empty()) {
            continue;
        }
        auto source = sourceOf(building);
        const auto same = [&](const Kept& k) { return k.taken && k.source == source; };
        const size_t at = now.size();
        const auto found = at < kept.size() && same(kept[at]) ? kept.begin() + std::ptrdiff_t(at)
                                                              : std::ranges::find_if(kept, same);
        if (found != kept.end()) {
            now.push_back(std::move(*found));
            continue;
        }
        auto taken = std::make_unique<Taken>();
        taken->envelope = envelopeOf(source);
        if (taken->envelope.empty()) {
            continue;
        }
        taken->box = boundsOf(taken->envelope);
        now.push_back({std::move(source), std::move(taken)});
    }
    kept = std::move(now);
    std::vector<Taken*> taken;
    std::vector<const Source*> sources;
    for (auto& k : kept) {
        taken.push_back(k.taken.get());
        sources.push_back(&k.source);
    }
    return assemble(taken, sources, style, finestPerMetre, maxTexels, &made);
}
} // namespace prkos::buildings
