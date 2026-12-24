#include "prkos/procgen/vegetation/field.hpp"
#include "internal.hpp"
#include <set>
#include <stdexcept>
#include <utility>

namespace prkos::vegetation {
namespace {
int cell(double x) {
    return int(std::floor(x / cellMetres));
}
Vec2 direction(Vec2 v) {
    return v * (1 / lengthOf(v));
}
std::uint32_t mix(std::uint32_t v) {
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    return v ^ (v >> 16);
}
double random01(std::uint32_t seed, int n) {
    return mix(seed + std::uint32_t(n)) / double(UINT32_MAX);
}
struct Path {
    const Surface& surface;
    std::vector<double> arc{0};
    std::vector<Vec2> tangent;
    std::uint32_t seed;
    int page;
    Path(const Surface& s, std::uint32_t base, int first) : surface(s), page(first) {
        auto key = [](std::uint64_t id) { return mix(std::uint32_t(id) ^ mix(std::uint32_t(id >> 32))); };
        seed = mix(base ^ key(s.owner)) ^ key(s.id) ^ mix(int(s.plane));
        if (s.knots.size() < 2 || !(s.density >= 0 && s.density <= 1) ||
            !(s.flowerChance >= 0 && s.flowerChance <= 1) || !(s.grassDensity >= 0 && s.grassDensity <= 1) ||
            !(s.moisture >= 0 && s.moisture <= 1) || int(s.plane) < 0 || int(s.plane) > 2) {
            throw std::invalid_argument("Invalid vegetation surface");
        }
        for (size_t i = 0; i < s.knots.size(); ++i) {
            const auto& k = s.knots[i];
            if (!(std::abs(k.position.x) <= 1e6 && std::abs(k.position.y) <= 1e6 && k.clearance >= 0 &&
                  std::isfinite(k.clearance))) {
                throw std::invalid_argument("Invalid surface knot");
            }
            if (i) {
                auto d = k.position - s.knots[i - 1].position;
                if (d.x <= 0) {
                    throw std::invalid_argument("Vegetation requires a left-to-right surface");
                }
                tangent.push_back(direction(d));
                arc.push_back(arc.back() + lengthOf(d));
            }
        }
    }
    bool corner(size_t i) const {
        return i > 0 && i < tangent.size() && math::dot(tangent[i - 1], tangent[i]) < .57;
    }
    Vec2 normal(size_t i, size_t edge) const {
        Vec2 t = i == 0 || i == tangent.size() || corner(i) ? tangent[edge]
                                                            : direction(tangent[i - 1] + tangent[i]);
        return {t.y, -t.x};
    }
    Root root(size_t i, double s, double height) const {
        double u = unit((s - arc[i]) / (arc[i + 1] - arc[i]));
        auto a = surface.knots[i], b = surface.knots[i + 1];
        auto p = a.position + (b.position - a.position) * u;
        auto n = direction(normal(i, i) * (1 - u) + normal(i + 1, i) * u);
        auto d = direction(n * .35 + Vec2{0, -.65});
        double room = std::max(0., std::lerp(a.clearance, b.clearance, u) - .015);
        int j = int(s * 2);
        double variation = std::lerp(random01(seed, j), random01(seed, j + 1), smooth(s * 2 - j));
        double h = std::min(room, height * (.64 + .36 * variation) * smooth((-n.y - .28) / .52));
        return {float(p.x), float(p.y), float(h < .045 ? 0 : h),    float(variation), float(d.x),
                float(d.y), float(s),   float(.88 * s / arc.back())};
    }
};
// Each page samples the same function at its shared boundary, including the fine grain.
void mask(Field& field, const Path& path, int page) {
    int columns = field.atlasSide / maskSide;
    int x0 = page % columns * maskSide, y0 = page / columns * maskSide;
    for (int y = 0; y < maskSide; ++y) {
        for (int x = 0; x < maskSide; ++x) {
            int s = (page - path.page) * (maskSide - 1) + x;
            auto hash = [&](int size) {
                int height = std::min(64, size * 5);
                int i = s / size, j = y / height;
                auto row = [&](int k) {
                    auto key = path.seed + mix(k);
                    return std::lerp(random01(key, i), random01(key, i + 1),
                                     smooth((s % size) / double(size)));
                };
                return std::lerp(row(j), row(j + 1), smooth((y % height) / double(height)));
            };
            double noise = hash(16) * .44 + hash(6) * .32 + hash(2) * .16 + hash(1) * .08;
            // A rock top has no downhill edge. Keep bare patches at every depth.
            double m = path.surface.mossAcross
                           ? unit((noise + path.surface.moisture * .36 - .66) * 4.5)
                           : unit((noise + path.surface.moisture * .62 - .49 - y / 142.) * 2.7);
            field.moss[(y0 + y) * field.atlasSide + x0 + x] = std::uint8_t(m * 255);
        }
    }
}
struct Batch {
    Patch patch;
    std::vector<Root> blades, tufts;
    std::vector<std::vector<Root>> flowers;
    std::vector<std::uint32_t> grass, soil, contour;
    bool meadow = false;
};
// At subpixel sizes retain the colour of each local group. A band across the
// entire 8 m patch would also paint through clearings and unplanted margins.
void meadowBands(Field& field, const Batch& batch, const Library& library) {
    struct Group {
        double weight{}, x{}, y{};
        Rgb colour{};
        float activation = 1;
    };
    std::map<int, Group> groups;
    for (size_t j = 0; j < batch.flowers.size(); ++j) {
        const auto& model = library.flowers[j];
        for (auto& r : batch.flowers[j]) {
            double span = 2 * r.height * model.form.flowerRadius;
            auto& g = groups[int(r.arc * 2)];
            g.activation = std::min(g.activation, r.activation);
            g.x += span * r.x;
            g.y += span * r.y;
            g.weight += span;
            for (size_t i = 0; i < 3; ++i) {
                g.colour[i] += float(span * model.species.petal[i]);
            }
        }
    }
    for (auto& [bin, g] : groups) {
        float x = float(g.x / g.weight), y = float(g.y / g.weight);
        float radius = float(std::min(.25, .5 * g.weight));
        for (auto& c : g.colour) {
            c /= float(g.weight);
        }
        field.bands.push_back({x - radius, y, x + radius, y, g.colour, g.activation});
    }
}
template <class T> Range append(std::vector<T>& dst, std::vector<T> src) {
    auto start = std::uint32_t(dst.size());
    dst.insert(dst.end(), src.begin(), src.end());
    return {start, std::uint32_t(src.size())};
}
void populate(std::vector<Batch>& batches, Field& field, const Library& library, const Path& path) {
    auto& surface = path.surface;
    auto& vertices = field.sections;
    const auto height = library.grassHeight;
    auto addSection = [&](Root root, double depth) {
        for (float row : {0.f, .5f, 1.f, -1.f}) {
            vertices.push_back({root, row, float(path.page), float(depth)});
        }
        return std::uint32_t(vertices.size() - 4);
    };
    auto start = batches.size();
    auto site = surface.sites.begin();
    std::uint32_t last = 0;
    for (size_t i = 0; i < path.tangent.size(); ++i) {
        bool split = i == 0 || path.corner(i);
        if (split) {
            last = addSection(path.root(i, path.arc[i], height), surface.knots[i].depth);
        }
        auto a = surface.knots[i].position, b = surface.knots[i + 1].position;
        const double length = path.arc[i + 1] - path.arc[i];
        // Mandatory knots preserve the exact polyline. Densify on either side of a bend.
        auto step = .25;
        auto turnCos = math::dot(path.normal(i, i), path.normal(i + 1, i));
        if (turnCos < .966) {
            step = turnCos < .866 ? .0625 : .125;
        }
        std::vector<double> cuts;
        for (int axis = 0; axis < 2; ++axis) {
            for (int j = cell(std::min(a[axis], b[axis])) + 1; j <= cell(std::max(a[axis], b[axis])); ++j) {
                double t = (j * cellMetres - a[axis]) / (b[axis] - a[axis]);
                if (t > 0 && t < 1) {
                    cuts.push_back(t * length);
                }
            }
        }
        for (double k = step; k < length; k += step) {
            cuts.push_back(k);
        }
        if (surface.density < 1 || surface.grassDensity < 1) {
            for (double s = (std::floor(path.arc[i] * 2) + 1) * .5; s < path.arc[i + 1]; s += .5) {
                cuts.push_back(s - path.arc[i]);
            }
        }
        cuts.push_back(length);
        std::sort(cuts.begin(), cuts.end());
        double begin = path.arc[i];
        for (double cut : cuts) {
            double end = path.arc[i] + cut;
            if (end - begin < 1e-8) {
                continue;
            }
            double middle = (begin + end) * .5;
            auto next =
                addSection(path.root(i, end, height),
                           std::lerp(surface.knots[i].depth, surface.knots[i + 1].depth, cut / length));
            if (!surface.knots[i].plantNext ||
                (surface.density < 1 &&
                 random01(path.seed ^ 0xad2131u, int(middle * 2)) >= surface.density)) {
                last = next;
                begin = end;
                continue;
            }
            auto centre = path.root(i, middle, height);
            int x = cell(centre.x), y = cell(centre.y);
            // A clearing may span several knots, including two parts of the same cell.
            if (split || batches.size() == start || batches.back().patch.end + 1e-8 < begin ||
                batches.back().patch.column != x || batches.back().patch.row != y) {
                split = false;
                auto& batch = batches.emplace_back();
                batch.meadow = !surface.sites.empty();
                batch.flowers.resize(library.flowers.size());
                auto& patch = batch.patch;
                patch.owner = surface.owner;
                patch.surface = surface.id;
                patch.plane = surface.plane;
                patch.begin = begin;
                patch.column = x;
                patch.row = y;
                patch.activation = vertices[last].root.activation;
            }
            auto& batch = batches.back();
            batch.patch.end = end;
            // Follow original terrain knots without keeping the dense grass subdivisions.
            if (batch.contour.empty()) {
                batch.contour.push_back(last);
                batch.contour.push_back(next);
            } else if (begin == path.arc[i]) {
                batch.contour.push_back(next);
            } else {
                batch.contour.back() = next;
            }
            auto connect = [&](std::vector<std::uint32_t>& dest, int from, int to) {
                dest.insert(dest.end(),
                            {last + from, next + from, next + to, last + from, next + to, last + to});
            };
            connect(batch.soil, 0, 3);
            const bool grassy = surface.grassDensity == 1 ||
                                random01(path.seed ^ 0xea59u, int(middle * 2)) < surface.grassDensity;
            if (grassy && (vertices[last].root.height > 0 || vertices[next].root.height > 0)) {
                connect(batch.grass, 0, 1);
                connect(batch.grass, 1, 2);
            }
            // Source positions are measured on the entire support, never from a cell edge.
            auto samples = [&](int perMetre, auto emit) {
                for (int j = int(std::ceil(begin * perMetre - .5)); (j + .5) / perMetre < end; ++j) {
                    double s = (j + .5) / perMetre;
                    Root root = path.root(i, s, height);
                    if (root.height > 0) {
                        emit(root, j, s);
                    }
                }
            };
            if (grassy) {
                samples(100, [&](Root r, int, double) { batch.blades.push_back(r); });
                samples(10, [&](Root r, int, double) { batch.tufts.push_back(r); });
            }
            if (!surface.sites.empty()) {
                // Consume each site once, even at a cell edge or after a clearing.
                for (; site != surface.sites.end() && site->arc < end; ++site) {
                    if (site->arc < begin) {
                        continue;
                    }
                    auto r = path.root(i, site->arc, height);
                    r.y += float(site->offset);
                    r.height = float(site->scale);
                    r.phase = float(.5 + .5 * site->warmth);
                    batch.flowers.at(site->model).push_back(r);
                }
            } else if (surface.flowers && !library.flowers.empty()) {
                samples(2, [&](Root r, int j, double s) {
                    auto rand = [&](int k) { return random01(path.seed ^ 0xb73891u, j * 5 + k); };
                    if (rand(0) >= surface.flowerChance) {
                        return;
                    }
                    auto model = size_t(mix(path.seed + j) % library.flowers.size());
                    double scale = .41 + .55 * rand(1);
                    double room = std::lerp(surface.knots[i].clearance, surface.knots[i + 1].clearance,
                                            (s - path.arc[i]) / length);
                    if (library.flowers[model].radius * scale > room || r.dy > -.96) {
                        return;
                    }
                    r.height = float(scale);
                    r.phase = float(rand(2));
                    batch.flowers[model].push_back(r);
                });
            }
            begin = end;
            last = next;
        }
    }
}
} // namespace
Field plantField(const Library& library, std::span<const Surface> surfaces, std::uint32_t seed) {
    Field field;
    if (!(library.grassHeight >= .05 && library.grassHeight <= 1 && library.flexibility >= 0 &&
          library.flexibility <= 1)) {
        throw std::invalid_argument("Invalid grass profile");
    }
    field.grassHeight = library.grassHeight;
    field.flexibility = library.flexibility;
    field.reach = library.grassHeight + .1;
    for (const auto& model : library.flowers) {
        field.maxDiameter = std::max(field.maxDiameter, 2 * model.form.flowerRadius);
        field.flowerHeights.push_back(model.form.axis.back().y + model.form.flowerRadius);
        field.reach = std::max(field.reach, model.radius);
    }
    std::vector<Path> paths;
    int pages = 0;
    std::set<std::tuple<std::uint64_t, std::uint64_t, Plane>> seen;
    for (const auto& s : surfaces) {
        if (!seen.emplace(s.owner, s.id, s.plane).second) {
            throw std::invalid_argument("Duplicate surface binding");
        }
        auto& path = paths.emplace_back(s, seed, pages);
        pages += int(std::ceil(path.arc.back() / cellMetres));
        if (pages > 4096) {
            throw std::length_error("Moss atlas exceeds 8192 pixels");
        }
    }
    field.atlasSide = maskSide * std::max(1, int(std::ceil(std::sqrt(pages))));
    field.moss.resize(field.atlasSide * field.atlasSide);
    std::vector<Batch> batches;
    for (const auto& path : paths) {
        for (int p = 0; p < int(std::ceil(path.arc.back() / cellMetres)); ++p) {
            mask(field, path, path.page + p);
        }
        populate(batches, field, library, path);
    }
    // Allocate each resident buffer once. Release patch storage as its contents are packed.
    size_t roots = 0, indices = 0;
    for (const auto& b : batches) {
        roots += b.blades.size() + b.tufts.size();
        for (const auto& group : b.flowers) {
            roots += group.size();
        }
        indices += b.grass.size() + b.soil.size();
    }
    field.roots.reserve(roots);
    field.indices.reserve(indices);
    // Reduce once at preparation, before instance ranges are flattened. Keep clearings separate.
    for (auto& b : batches) {
        double width = 0;
        Rgb mean{};
        for (size_t j = 0; j < b.flowers.size(); ++j) {
            const auto& m = library.flowers[j];
            field.flowerCount += b.flowers[j].size();
            if (b.meadow) {
                continue;
            }
            for (const auto& r : b.flowers[j]) {
                const double span = 2 * m.form.flowerRadius * r.height;
                width += span;
                for (size_t c = 0; c < 3; ++c) {
                    mean[c] += float(span * m.species.petal[c]);
                }
            }
        }
        if (b.meadow) {
            b.patch.cover.first = std::uint32_t(field.bands.size());
            meadowBands(field, b, library);
            b.patch.cover.count = std::uint32_t(field.bands.size()) - b.patch.cover.first;
        } else if (width > 0) {
            const float coverage = float(std::min(1., width / (b.patch.end - b.patch.begin)));
            constexpr Rgb green{.29f, .64f, .26f};
            for (size_t c = 0; c < 3; ++c) {
                mean[c] = std::lerp(green[c], float(mean[c] / width), coverage);
            }
            b.patch.cover = {std::uint32_t(field.bands.size()), std::uint32_t(b.contour.size() - 1)};
            for (size_t j = 1; j < b.contour.size(); ++j) {
                const auto& a = field.sections[b.contour[j - 1]].root;
                const auto& z = field.sections[b.contour[j]].root;
                field.bands.push_back({a.x, a.y, z.x, z.y, mean, a.activation});
            }
        }
        field.sourceCount += b.blades.size();
        b.patch.blades = append(field.roots, std::move(b.blades));
    }
    for (auto& b : batches) {
        b.patch.tufts = append(field.roots, std::move(b.tufts));
    }
    for (size_t i = 0; i < library.flowers.size(); ++i) {
        for (auto& b : batches) {
            b.patch.flowers.push_back(append(field.roots, std::move(b.flowers[i])));
        }
    }
    for (auto& b : batches) {
        b.patch.grass = append(field.indices, std::move(b.grass));
    }
    for (auto& b : batches) {
        b.patch.soil = append(field.indices, std::move(b.soil));
        field.cells[{b.patch.column, b.patch.row}].push_back(std::move(b.patch));
    }
    return field;
}
std::vector<Surface> meadow(bool flat, double room, double moisture) {
    if (flat) {
        return {{1, 1, Plane::Ground, {{{0, 0}, room}, {{100, 0}, room}}, moisture, false}};
    }
    std::vector<Surface> result;
    for (int i = 0; i < 3; ++i) {
        auto& surface = result.emplace_back();
        surface.owner = 1;
        surface.id = i + 1;
        surface.plane = Plane(i);
        surface.flowers = i != 2;
        surface.moisture = moisture;
        for (int j = 0; j <= 400; ++j) {
            double x = j * .25, u = x - 50;
            auto wave = [](double t) { return turn({0, 1}, t).x; };
            double y = i == 0 ? -1.02 + .55 * wave(u * .77 + 1.5) + .28 * wave(u * 1.45 - 2)
                       : i == 1
                           ? .28 + .34 * wave(u * 1.17 + .8) + .22 * wave(u * 2.03) + .065 * wave(u * 3.2)
                           : 1.65 + .27 * wave(u * 1.4 - 1.6) + .08 * wave(u * 2.7);
            double clearance = i == 1 ? room : 20;
            surface.knots.push_back({{x, y}, clearance});
        }
    }
    return result;
}
std::vector<Surface> longMeadow(double room, double moisture) {
    return {{1, 1, Plane::Ground, {{{0, 0}, room}, {{3000, 0}, room}}, moisture, true}};
}
Projection project(const View& view, Plane plane) {
    if (view.walkSpan > 0) {
        return {view.centre, view.scale};
    }
    double factor = plane == Plane::Back ? .64 : plane == Plane::Front ? 1.18 : 1.;
    return {view.centre, view.scale * factor};
}
Visible select(const Field& field, View& view) {
    if (!(view.width > 0 && view.height > 0 && view.scale > 0 && std::isfinite(view.scale) &&
          std::abs(view.centre.x) < 1e7 && std::abs(view.centre.y) < 1e7 &&
          std::max(view.width, view.height) / view.scale < 1e8)) {
        throw std::invalid_argument("Invalid vegetation view");
    }
    Visible visible;
    for (int i = 0; i < 3; ++i) {
        if (!view.layers && i != 1) {
            continue;
        }
        auto proj = project(view, Plane(i));
        const double automaticScale = proj.scale * (view.economical ? .65 : 1.);
        double pixels = field.grassHeight * automaticScale;
        Grass& old = view.previous[i];
        double near = 80 * (old == Grass::Blades ? .9 : old == Grass::Automatic ? 1. : 1.1);
        double far = 15 * (old == Grass::Strip ? 1.1 : old == Grass::Automatic ? 1. : .9);
        old = pixels >= near ? Grass::Blades : pixels >= far ? Grass::Tufts : Grass::Strip;
        auto& coverage = view.coverage[i];
        coverage = view.flowerDetail == FlowerDetail::Coverage ||
                   (view.flowerDetail == FlowerDetail::Automatic &&
                    field.maxDiameter * automaticScale < (coverage ? 2.2 : 1.8));
        auto& detail = view.detailed[i];
        bool initial = detail.size() != field.flowerHeights.size();
        detail.resize(field.flowerHeights.size());
        for (size_t j = 0; j < detail.size(); ++j) {
            detail[j] = view.flowerDetail == FlowerDetail::Full ||
                        (view.flowerDetail == FlowerDetail::Automatic && !coverage &&
                         field.flowerHeights[j] * automaticScale >= 80 * (initial     ? 1.
                                                                          : detail[j] ? .9
                                                                                      : 1.1));
        }
        double w = view.width * .5 / proj.scale + field.reach,
               h = view.height * .5 / proj.scale + field.reach;
        auto column = field.cells.lower_bound({cell(proj.centre.x - w), INT32_MIN});
        while (column != field.cells.end() && column->first.first <= cell(proj.centre.x + w)) {
            const int x = column->first.first;
            auto it = field.cells.lower_bound({x, cell(proj.centre.y - h)});
            column = field.cells.upper_bound({x, INT32_MAX});
            while (it != field.cells.end() && it->first.first == x &&
                   it->first.second <= cell(proj.centre.y + h)) {
                for (auto& patch : it->second) {
                    if (int(patch.plane) != i) {
                        continue;
                    }
                    ++visible.visited;
                    bool active = view.frame.growth > patch.activation;
                    if (!view.soil && (!active || (!view.grassEnabled && !view.flowers &&
                                                   !(view.moss && view.mossOverlay)))) {
                        continue;
                    }
                    visible.patches[i].push_back(&patch);
                    if (active && view.grassEnabled) {
                        visible.sources += patch.blades.count;
                    }
                }
                ++it;
            }
        }
        std::sort(visible.patches[i].begin(), visible.patches[i].end(),
                  [](auto* a, auto* b) { return a->soil.first < b->soil.first; });
    }
    return visible;
}
double growthAt(const Root& root, double growth) {
    return smooth((growth - root.activation) / .12);
}
double bendAt(const Root& r, Plane plane, const View& view, double flexibility) {
    double t = view.frame.seconds, x = r.x * .95 + r.y * .32;
    double wind =
        .52 * std::sin(x - t * 2.3) + .29 * std::sin(.46 * x - t * 1.4) + .19 * std::sin(2.1 * x - t * 3.1);
    double bend = view.frame.wind * flexibility * wind;
    for (const auto& c : view.contacts) {
        if (c.plane == plane && c.radius > 0) {
            bend += c.strength * (1 - smooth(math::length(c.position - Vec2{r.x, r.y}) / c.radius));
        }
    }
    return bend;
}
Vec2 grassPoint(const Root& r, double row, double growth, double bend) {
    double x = std::clamp(bend, -.55, .55) * (row == .5 ? .30 : row);
    double y = std::sqrt(std::max(0., row * row - x * x));
    Vec2 d{r.dx, r.dy}, t{-r.dy, r.dx};
    return Vec2{r.x, r.y} + (d * y + t * x) * (r.height * growthAt(r, growth));
}
} // namespace prkos::vegetation
