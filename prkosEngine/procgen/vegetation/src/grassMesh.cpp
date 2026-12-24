#include "grassAtlas.hpp"
#include "internal.hpp"
#include "prkos/procgen/vegetation/grass.hpp"
#include <algorithm>
#include <cmath>

namespace prkos::grass {
namespace {
using vegetation::smooth;
double noise(double x, double y, std::uint32_t seed) {
    int i = int(x), j = int(y);
    auto hash = [&](int a, int b) {
        unsigned n = seed + unsigned(a) * 2654435761u + unsigned(b) * 2246822519u;
        n = (n ^ (n >> 16)) * 0x7feb352du;
        n = (n ^ (n >> 15)) * 0x846ca68bu;
        return (n ^ (n >> 16)) * (2. / UINT32_MAX) - 1;
    };
    auto row = [&](int k) { return std::lerp(hash(i, k), hash(i + 1, k), smooth(x - i)); };
    return std::lerp(row(j), row(j + 1), smooth(y - j));
}
struct Section {
    int column, band;
    double lo, hi, d, e, height;
};
using Run = std::vector<Section>;
struct Quality {
    int rows;
    int vertices;
    int spacing = 0;
};
constexpr Quality quality[] = {{3, 3}, {2, 2}, {1, 2}};
// Start with whole occupied intervals. A narrow crossing is assigned to one band only.
Run column(const Patch& p, int x, int rows) {
    auto& m = p.mask;
    auto& style = p.style;
    double q = m.q(), s = (x + .5) * q, w = p.depth(s);
    Run out;
    for (int y = 0; y * q < w;) {
        if (!m.occupied(x, y)) {
            ++y;
            continue;
        }
        int first = y;
        do {
            ++y;
        } while (m.occupied(x, y));
        double span = (y - first) * q;
        // The character walks at half depth. Keep the inner foreground
        // row entirely in front, even for a symmetric, fully covered bed.
        auto boundary = [&](int i) {
            if (rows == 3 && i == 1) {
                return .5 * w - std::min(.375, .25 * w);
            }
            if (rows == 3 && i == 2) {
                return .5 * w;
            }
            return i * w / rows;
        };
        int primary = 0;
        while (primary + 1 < rows && (first + y) * .5 * q >= boundary(primary + 1)) {
            ++primary;
        }
        for (int band = 0; band < rows; ++band) {
            bool single = span < .18;
            if (single && band != primary) {
                continue;
            }
            double lo = single ? first * q : std::max(first * q, boundary(band));
            double hi = single ? y * q : std::min(y * q, boundary(band + 1));
            if (hi <= lo) {
                continue;
            }
            double sum = 0, d = 0, dist = 0;
            for (int j = first; j < y; ++j) {
                double a = std::max(lo, j * q), b = std::min(hi, (j + 1) * q);
                if (a >= b) {
                    continue;
                }
                double weight = m.coverage(x, j) * (b - a);
                sum += weight;
                d += weight * (a + b) * .5;
                dist = std::max(dist, double(m.distance(x, j)));
            }
            if (sum == 0) {
                continue;
            }
            d /= sum;
            // At medium detail the two foreground rows share one crown.
            // Keep a representative next to the walk only if grass reaches it.
            if (rows == 2 && hi == .5 * w) {
                d = std::max(d, hi - std::min(.1875, .125 * w));
            }
            if (!p.allowed(s, d)) {
                continue;
            }
            double e = smooth(dist / style.edgeWidth);
            double crown = std::pow(e, style.crownPower);
            double n = noise(s / style.variationScale, d / style.variationScale, style.seed);
            double h =
                style.height * std::lerp(style.edgeHeight, 1., crown) * (1 + style.heightVariation * n);
            if (style.profile && p.bed.region) {
                auto& region = *p.bed.region;
                auto& profile = *style.profile;
                double scale = region.height / style.height;
                double full = region.height *
                              (1 + style.heightVariation * noise(s / style.variationScale,
                                                                 d / style.variationScale, region.seed));
                full *= 1 + .15 * std::max(0., noise(s / 2.5, d / .85, region.seed + 413));
                full = std::clamp(full, profile.low * scale, std::min(region.maximum, profile.high * scale));
                double weight = d < .5 * w ? region.frontWeight() : 1 - region.frontWeight();
                h = full * std::lerp(style.edgeHeight, 1., crown) * p.landing(s) * (.65 + .55 * weight);
                h = std::min(h, d < .5 * w ? .49 : region.maximum);
                if (weight == 0)
                    continue;
            }
            if (band != primary) {
                h *= smooth((span - .18) / .12);
            }
            if (!p.meadow.zones.empty()) {
                double z = d / w;
                auto f = p.meadow.sample(s, z);
                // Keep a low verge in front of the actors and let blooms break the skyline.
                double reach = .55 + .52 * smooth((z - .18) / .48);
                h *= f.height * reach * (1 - .30 * f.bloom) * smooth(f.density / .55);
                if (z < .5) {
                    h = std::min(h, .50);
                }
            }
            if (h > .0001) {
                out.push_back({x, band, lo, hi, d, e, h});
            }
        }
    }
    return out;
}
// Greedy maximum-overlap matching. Iteration order resolves ties towards the front.
std::vector<Run> assemble(const Patch& p, int begin, int end, int rows) {
    std::vector<Run> runs;
    std::vector<size_t> active;
    int padding = p.style.profile ? p.mask.resolution : rootSpacing(p.style, p.mask.resolution);
    for (int x = begin - 2 - padding; x <= end + 2 + padding; ++x) {
        auto next = column(p, x, rows);
        std::vector<size_t> links(next.size(), SIZE_MAX);
        for (;;) {
            double best = 0;
            size_t from = 0, to = 0;
            for (auto& id : active) {
                if (id == SIZE_MAX) {
                    continue;
                }
                auto a = runs[id].back();
                for (size_t j = 0; j < next.size(); ++j) {
                    auto b = next[j];
                    if (links[j] != SIZE_MAX || a.band != b.band) {
                        continue;
                    }
                    double overlap = std::min(a.hi, b.hi) - std::max(a.lo, b.lo);
                    if (overlap > best) {
                        best = overlap;
                        from = size_t(&id - active.data());
                        to = j;
                    }
                }
            }
            if (best <= 0) {
                break;
            }
            links[to] = active[from];
            active[from] = SIZE_MAX;
        }
        for (size_t j = 0; j < next.size(); ++j) {
            if (links[j] == SIZE_MAX) {
                links[j] = runs.size();
                runs.emplace_back();
            }
            runs[links[j]].push_back(next[j]);
        }
        active = std::move(links);
    }
    std::erase_if(
        runs, [&](auto& r) { return r.size() < 2 || r.front().column >= end || r.back().column < begin; });
    return runs;
}
Vertex vertex(const Patch& p, Section sec) {
    double s = (sec.column + .5) * p.mask.q(), w = p.depth(s);
    auto a = p.surface.project(s, sec.d, w);
    return {float(a.x),
            float(a.y),
            0,
            0,
            float(s),
            0,
            float(std::abs(sec.d - .5 * w)),
            float(sec.e),
            float(noise(s / .75, sec.d / .75, p.style.seed + 19)),
            float(sec.height),
            0,
            float(sec.d / w)};
}
void link(Mesh& m, unsigned i, unsigned n) {
    for (unsigned j = i; j < i + n - 1; ++j) {
        m.indices.insert(m.indices.end(), {j, j + n, j + 1, j + 1, j + n, j + n + 1});
    }
}
// Each occupied part of a world bin supplies one root. The bin bounds
// constrain the root only. The blades of adjacent crowns overlap freely.
void crowns(const Patch& p, const Run& run, int start, int end, Quality q, std::array<Mesh, 2>& parts) {
    int step = q.spacing ? q.spacing : rootSpacing(p.style, p.mask.resolution);
    int stagger = run.front().band * step * 2 / 5;
    bool started[2]{};
    for (size_t first = 0, next; first < run.size(); first = next) {
        int x = run[first].column;
        int available = step - (x + stagger) % step;
        next = std::min(first + available, run.size());
        // A weighted median favours the supported centre of a partial bin.
        // Never average roots from disconnected depth intervals.
        double mass = 0;
        for (size_t i = first; i < next; ++i) {
            mass += run[i].height;
        }
        double fraction = .5 + .13 * noise(x, run[first].band, p.style.seed + 31);
        size_t mid = first;
        double target = fraction * mass;
        while (mid + 1 < next && target > run[mid].height) {
            target -= run[mid++].height;
        }
        const auto& anchor = run[mid];
        if (anchor.column < start || anchor.column >= end) {
            continue;
        }
        auto v = vertex(p, anchor);
        if (!p.meadow.zones.empty()) {
            auto f = p.meadow.sample(v.s, v.depth);
            // Thin whole crowns, leaving their low cover intact. Use world bins across pages.
            if (noise(anchor.column, anchor.band, p.meadow.seed + 67) * .5 + .5 > f.density + .16) {
                continue;
            }
            v.shade = float(f.warmth + .22 * v.shade);
        }
        int plane = v.depth < .5f;
        auto& mesh = parts[plane];
        if (!started[plane]) {
            ++mesh.spans;
            started[plane] = true;
        }
        // Separate variations in width, light and orientation break up the
        // silhouette without regenerating the atlas or adding per-leaf geometry.
        auto variation = [&](unsigned salt) {
            return noise(anchor.column, anchor.band, p.style.seed + salt);
        };
        double radius = .5 * p.style.repeatLength * (1 + .11 * variation(43));
        double support = std::min(1., (next - first) * 1.65 / step);
        radius *= std::sqrt(support * std::min(1., anchor.height / p.style.height));
        v.height *= float((.72 + .28 * support) * (1. + .07 * variation(47)));
        v.shade += float((p.meadow.zones.empty() ? .7 : .16) * variation(51));
        int layer = std::min(atlasLayers - 1, int((variation(53) + 1) * .5 * atlasLayers));
        if (p.style.profile && p.bed.region) {
            auto& m = *p.style.profile;
            auto& r = *p.bed.region;
            double weight = plane ? r.frontWeight() : 1 - r.frontWeight();
            radius = std::min(radius, step * p.mask.q() * .5 / (1 - m.overlap)) * (.8 + .4 * weight);
            v.height = std::min(v.height, float(plane ? .50 : r.maximum));
            layer = std::min(3, int(2 * (1 + variation(53))));
        }
        double sign = variation(59) > 0 ? 1 : -1;
        // A chord can lift the root off a crest. Pin its centre to the
        // sampled ground when the ends are asymmetric or the slope breaks.
        auto wing = [&](int side) {
            double reach = 0;
            while (reach < radius) {
                double nextReach = std::min(radius, reach + p.mask.q() * .5);
                if (!p.allowed(v.s + side * nextReach, anchor.d)) {
                    break;
                }
                reach = nextReach;
            }
            auto at = p.surface.project(v.s + side * reach, anchor.d, p.depth(v.s));
            return std::pair{at.x - v.x, at.y - v.y};
        };
        auto left = wing(-1), right = wing(1);
        unsigned base = unsigned(mesh.vertices.size());
        auto section = [&](int side, double dx, double dy) {
            v.u = float(2 * layer + .5 + sign * .5 * side);
            // Keep the triangle winding on steep walks even for very short leaves.
            dy = std::clamp(dy, -.70 * v.height, .70 * v.height);
            for (int k = 0; k < q.vertices; ++k) {
                v.v = float(k) / (q.vertices - 1);
                v.offsetX = float(dx);
                v.offsetY = float(dy * (1 - v.v));
                mesh.vertices.push_back(v);
            }
            unsigned count = unsigned(mesh.vertices.size()) - base;
            if (count > unsigned(q.vertices)) {
                link(mesh, base + count - 2 * q.vertices, q.vertices);
            }
        };
        if (left.first < -.0001) {
            section(-1, left.first, left.second);
        }
        if (std::abs(left.first + right.first) > .01 || std::abs(left.second + right.second) > .02) {
            section(0, 0, 0);
        }
        if (right.first > .0001) {
            section(1, right.first, right.second);
        }
    }
}
// The shader blends fractional edge coverage. Sort once, before upload,
// so a front leaf never rejects the colour behind its translucent margin.
void orderByDepth(Mesh& mesh) {
    std::vector<std::array<unsigned, 3>> triangles;
    triangles.reserve(mesh.indices.size() / 3);
    for (size_t i = 0; i < mesh.indices.size(); i += 3) {
        triangles.push_back({mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]});
    }
    std::stable_sort(triangles.begin(), triangles.end(),
                     [&](auto a, auto b) { return mesh.vertices[a[0]].depth > mesh.vertices[b[0]].depth; });
    mesh.indices.clear();
    for (auto triangle : triangles) {
        mesh.indices.insert(mesh.indices.end(), triangle.begin(), triangle.end());
    }
}
// The thin base uses a material mask with neighbour gutters. Follow every walk break
// and depth change without tessellating individual occupied cells.
void moss(const Patch& p, Slice& slice, int begin, int end, int rows) {
    auto& m = p.bed.region ? p.cover : p.mask;
    auto& mesh = slice.base;
    double q = m.q();
    int x0 = end, x1 = begin, y0 = rows, y1 = 0;
    slice.pitch = end - begin + 2;
    slice.rows = rows + 2;
    slice.pixels.resize(4 * slice.pitch * slice.rows);
    for (int x = begin - 1; x <= end; ++x) {
        for (int y = -1; y <= rows; ++y) {
            int index = 4 * ((y + 1) * slice.pitch + x - begin + 1);
            const int coverage = m.coverage(x, y);
            int c = coverage;
            if (c && p.bed.region) {
                auto& r = *p.bed.region;
                if ((1 + noise((x + .5) * q / .6, (y + .5) * q / .3, r.seed + 17)) * .5 > r.ground)
                    c = 0;
            }
            if (c && !p.meadow.zones.empty()) {
                double arc = (x + .5) * q;
                auto f = p.meadow.sample(arc, (y + .5) * q / p.depth(arc));
                c = int(c * smooth(f.density / .69));
            }
            slice.pixels[index] = std::uint8_t(c);
            slice.pixels[index + 1] = p.bed.region
                                          ? std::uint8_t(p.mask.coverage(x, y))
                                          : std::uint8_t(255 * smooth(m.distance(x, y) / p.style.edgeWidth));
            if (coverage && x >= begin && x < end && y >= 0 && y < rows) {
                x0 = std::min(x0, x);
                x1 = std::max(x1, x + 1);
                y0 = std::min(y0, y);
                y1 = std::max(y1, y + 1);
            }
        }
    }
    std::set<double> knots{x0 * q, std::min(x1 * q, p.surface.line.back().arc)};
    for (auto a : p.surface.line) {
        if (a.arc > x0 * q && a.arc < x1 * q) {
            knots.insert(a.arc);
        }
    }
    if (!p.bed.widths.empty()) {
        for (int x = x0 + 1; x < x1; ++x) {
            knots.insert(x * q);
        }
    }
    slice.top = 1e8;
    slice.bottom = -1e8;
    // Include the longest accent and the maximum wind deflection for tall grass.
    double margin = std::max(1., p.style.height * (1 + p.style.heightVariation) * 1.22 * 1.30);
    if (p.bed.region)
        margin = std::max(margin, 3.);
    for (double s : knots) {
        double w = p.depth(s);
        for (int y : {y0, y1}) {
            double d = std::min(w, y * q);
            auto v = p.surface.project(s, d, w);
            mesh.vertices.push_back({float(v.x + .002 * v.nx), float(v.y + .002 * v.ny), 0, 0, float(s),
                                     float((d / q + 1) / slice.rows), -1, 0, float(d), 0,
                                     float((s / q - begin + 1) / slice.pitch), float(d / w)});
            slice.top = std::min(slice.top, v.y - margin);
            slice.bottom = std::max(slice.bottom, v.y + 1);
        }
        if (mesh.vertices.size() >= 4) {
            link(mesh, unsigned(mesh.vertices.size()) - 4, 2);
        }
    }
    slice.left = mesh.vertices.front().x - margin;
    slice.right = mesh.vertices.back().x + margin;
}
// Stamp a broad canopy and a tight contact ellipse from the same LOD0 roots
// for all detail levels. Taking the maximum avoids double-darkening overlaps.
void rootShade(const Patch& p, int index, Slice& slice) {
    const int r = p.mask.resolution;
    const int start = index * 8 * r - 1;
    auto stamp = [&](const Vertex& v) {
        double size = std::clamp(v.height / p.style.height, .25, 1.);
        double rx = std::min(shadeRadius, p.style.repeatLength * .41) * (.63 + .37 * size);
        double ry = std::min(.72, .29 * p.depth(v.s)) * (.68 + .32 * size);
        double cx = v.s * r - start - .5, cy = v.depth * p.depth(v.s) * r + .5;
        rx *= r;
        ry *= r;
        int right = std::min(slice.pitch - 1, int(cx + rx));
        int bottom = std::min(slice.rows - 1, int(cy + ry));
        for (int y = std::max(0, int(cy - ry)); y <= bottom; ++y) {
            double dy = (y - cy) / ry;
            for (int x = std::max(0, int(cx - rx)); x <= right; ++x) {
                double dx = (x - cx) / rx;
                double d2 = dx * dx + dy * dy;
                if (d2 >= 1.) {
                    continue;
                }
                auto* pixel = &slice.pixels[4 * (y * slice.pitch + x)];
                if (pixel[0]) {
                    pixel[2] = std::max(pixel[2], std::uint8_t(255 * size * (1 - smooth(d2))));
                    pixel[3] = std::max(pixel[3], std::uint8_t(255 * (1 - smooth(5 * d2))));
                }
            }
        }
    };
    for (int i = index - 1; i <= index + 1; ++i) {
        auto source = p.slices.find(i);
        if (source == p.slices.end()) {
            continue;
        }
        for (auto& row : source->second.strips[0]) {
            const Vertex* last = nullptr;
            for (auto& v : row.vertices) {
                if (v.v == 0 && v.u >= 0 && (!last || last->s != v.s || last->depth != v.depth)) {
                    stamp(v);
                    last = &v;
                }
            }
        }
    }
}
// All cuts share the same atlas and the two existing draw ranges.
// The edge encodes downward height, with a projected front offset on the shared walk.
void ornaments(const Patch& p, int index, int lod, std::array<Mesh, 2>& parts) {
    const auto& m = *p.style.profile;
    const auto& r = *p.bed.region;
    double begin = index * 8, end = std::min(begin + 8, p.surface.line.back().arc);
    auto q = p.mask.q();
    auto sample = [&](int n, unsigned salt) { return .5 + .5 * noise(n, 0, r.seed + salt); };
    auto occupied = [&](double s, double u) {
        return p.allowed(s, u * p.depth(s)) && p.cover.bits(int(s / q), int(u * p.depth(s) / q)) != 0;
    };
    auto card = [&](double s, double u, double h, double width, int layer, double shade) {
        if (!occupied(s, u))
            return;
        auto& mesh = parts[u < .5];
        auto pos = p.surface.project(s, p.depth(s) * u, p.depth(s));
        unsigned base = unsigned(mesh.vertices.size());
        for (int side : {-1, 1}) {
            double reach = 0;
            while (reach < width * .5) {
                double next = std::min(reach + q * .5, width * .5);
                if (!occupied(s + side * next, u))
                    break;
                reach = next;
            }
            auto foot =
                p.surface.project(s + side * reach, u * p.depth(s + side * reach), p.depth(s + side * reach));
            for (int j : {0, 1}) {
                mesh.vertices.push_back({float(pos.x), float(pos.y), float(foot.x - pos.x),
                                         float((foot.y - pos.y) * (1 - j)), float(s), float(j),
                                         float(std::abs(u - .5) * p.depth(s)), 1, float(shade), float(h),
                                         float(2 * layer + (side + 1) / 2), float(u)});
            }
        }
        link(mesh, base, 2);
        ++mesh.spans;
    };
    for (int n = index * 16; n < (index + 1) * 16; ++n) {
        double start = .5 * n;
        if (start >= end)
            break;
        double s = start + .11 + .28 * sample(n, 168);
        if (m.enabled[Short] && lod < 2 && sample(n, 170) < r.shortGrass * r.ground)
            card(s, .035, .05 + .07 * sample(n, 171), .60, n % 4, .2);
        if (m.enabled[Edge] && sample(n, 182) < r.edge) {
            auto& mesh = parts[1];
            double D = std::clamp(r.overhang * (.53 + r.irregularity * (sample(n, 183) - .5)), .05, .30);
            std::set<double> cuts{start, std::min(start + .5, end)};
            if (start + .25 < end)
                cuts.insert(start + .25);
            for (auto& k : p.surface.line)
                if (k.arc > start && k.arc < start + .5)
                    cuts.insert(k.arc);
            // Split at any masked cell boundary to avoid bridging a cut.
            for (double x = start + q; x < start + .5 && x < end; x += q)
                if (occupied(x - .5 * q, 0) != occupied(x + .5 * q, 0))
                    cuts.insert(x);
            auto it = cuts.begin();
            double a = *it;
            for (++it; it != cuts.end(); ++it) {
                double b = *it;
                if (occupied((a + b) * .5, 0)) {
                    unsigned base = unsigned(mesh.vertices.size());
                    for (double arc : {a, b}) {
                        auto root = p.surface.project(arc, 0, p.depth(arc));
                        for (double t : {0., .45, 1.}) {
                            double down = D * t * t + .06 * std::sin(1.57079632679 * t) * p.surface.halfSpan;
                            mesh.vertices.push_back({float(root.x), float(root.y), 0, float(down), float(arc),
                                                     float(t), 1, 1, -.38f, 0,
                                                     float(2 * (n % 4) + 2 * (arc - start)), 0});
                        }
                    }
                    link(mesh, base, 3);
                    ++mesh.spans;
                }
                a = b;
            }
        }
        if (lod < 2 && m.enabled[Rosettes] && sample(n, 199) < r.rosettes && p.landing(s) > .95)
            card(s, .70 + .28 * sample(n, 203), std::clamp((.55 + .50 * sample(n, 202)) * r.scale, .5, 1.2),
                 (.59 + .17 * sample(n, 207)) * r.scale, 4, -.14 + .32 * sample(n, 204));
    }
    if (lod == 2)
        return;
    for (int n = index * 64; n < (index + 1) * 64; ++n) {
        double s = (n + .2 + .6 * sample(n, 511)) / 8.;
        if (s >= end)
            break;
        if (m.enabled[Flowers] && sample(n, 512) < r.flowers) {
            double u = sample(n, 513) > .50 ? .12 : .61;
            card(s, u, .18 + .17 * sample(n, 514), .16, 5, 2 * sample(n, 515) - 1);
        }
        if (m.enabled[Tall] && sample(n, 610) < r.heads && p.landing(s) > .99) {
            auto list = column(p, int(s / q), 2);
            if (list.empty())
                continue;
            auto v = vertex(p, list.back());
            auto& mesh = parts[v.depth < .5f];
            unsigned at = unsigned(mesh.vertices.size());
            v.height = float(std::min(r.maximum, double(v.height) * 1.62));
            v.u = -1;
            for (float side : {-.007f, .007f}) {
                v.offsetX = side;
                v.v = 0;
                mesh.vertices.push_back(v);
                v.offsetX = side * 1.6f + .015f;
                v.v = 1;
                mesh.vertices.push_back(v);
            }
            link(mesh, at, 2);
            ++mesh.accents;
        }
    }
}
} // namespace
void Patch::mesh(bool all) {
    std::map<int, int> columns;
    for (auto& [key, page] : mask.pages) {
        columns[key.first] = std::max(columns[key.first], key.second + 1);
    }
    std::erase_if(slices, [&](auto& pair) { return !columns.contains(pair.first); });
    for (auto [index, count] : columns) {
        auto& slice = slices[index];
        if (!all && slice.revision && std::ranges::none_of(mask.pages, [&](auto& entry) {
                return entry.first.first == index && entry.second.revision == mask.revision;
            })) {
            continue;
        }
        slice = {};
        slice.revision = mask.revision;
        int begin = 8 * index * mask.resolution, end = begin + 8 * mask.resolution;
        for (int y = 0; y < count; ++y) {
            slice.pages += mask.pages.contains({index, y});
        }
        moss(*this, slice, begin, end, 2 * count * mask.resolution);
        for (int lod = 0; lod < 3; ++lod) {
            auto& meshes = slice.strips[lod];
            auto q = quality[lod];
            if (style.profile && bed.region) {
                q.rows = lod == 2 || oneRow ? 1 : 2;
                q.spacing = int(mask.resolution * (lod == 0 ? .20 : lod == 1 ? .25 : .50) + .5);
                ornaments(*this, index, lod, meshes);
                if (!style.profile->enabled[Tall]) {
                    for (auto& row : meshes)
                        orderByDepth(row);
                    continue;
                }
            }
            auto runs = assemble(*this, begin, end, q.rows);
            auto score = [](const Run& r) {
                double sum = 0;
                for (auto& a : r) {
                    sum += a.hi - a.lo;
                }
                return sum;
            };
            std::stable_sort(runs.begin(), runs.end(), [&](auto& a, auto& b) { return score(a) > score(b); });
            std::vector<int> budget(count, 64);
            for (auto& run : runs) {
                int owner = std::min(count - 1, int(run[run.size() / 2].d / 2));
                if (budget[owner]-- <= 0) {
                    ++meshes[0].omitted;
                    continue;
                }
                crowns(*this, run, begin, end, q, meshes);
            }
            if (!style.profile && lod == 0 && style.accentsPerM) {
                auto& part = meshes[0];
                for (int n = index * 8 * style.accentsPerM; n < (index + 1) * 8 * style.accentsPerM; ++n) {
                    int x = int((n + .5) * mask.resolution / style.accentsPerM);
                    auto list = column(*this, x, q.rows);
                    if (list.empty()) {
                        continue;
                    }
                    auto v = vertex(*this, list.back());
                    auto& target = v.depth < .5 ? meshes[1] : part;
                    unsigned base = unsigned(target.vertices.size());
                    v.height *= float(1.135 + .085 * noise(v.s, 3, style.seed));
                    v.u = -1;
                    v.x -= .006f;
                    target.vertices.push_back(v);
                    v.x += .012f;
                    target.vertices.push_back(v);
                    v.x += .013f;
                    v.v = 1;
                    target.vertices.push_back(v);
                    target.indices.insert(target.indices.end(), {base, base + 1, base + 2});
                    ++target.accents;
                }
            }
            for (auto& mesh : meshes) {
                orderByDepth(mesh);
            }
        }
    }
    // Both neighbours must have their final geometry before shading the seam.
    for (auto& [index, slice] : slices) {
        if (slice.revision == mask.revision) {
            if (style.profile) {
                for (auto& qualityRows : slice.strips)
                    for (auto& part : qualityRows) {
                        part.vertices.shrink_to_fit();
                        part.indices.shrink_to_fit();
                    }
            }
            rootShade(*this, index, slice);
        }
    }
}
} // namespace prkos::grass
