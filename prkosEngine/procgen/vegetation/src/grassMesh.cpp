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
    int padding = rootSpacing(p.style, p.mask.resolution);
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
    int step = rootSpacing(p.style, p.mask.resolution);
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
    auto& m = p.mask;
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
            if (c && !p.meadow.zones.empty()) {
                double arc = (x + .5) * q;
                auto f = p.meadow.sample(arc, (y + .5) * q / p.depth(arc));
                c = int(c * smooth(f.density / .69));
            }
            slice.pixels[index] = std::uint8_t(c);
            slice.pixels[index + 1] = std::uint8_t(255 * smooth(m.distance(x, y) / p.style.edgeWidth));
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
            if (lod == 0 && style.accentsPerM) {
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
            rootShade(*this, index, slice);
        }
    }
}
} // namespace prkos::grass
