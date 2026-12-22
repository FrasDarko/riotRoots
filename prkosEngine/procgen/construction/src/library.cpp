#include "prkos/procgen/construction/library.hpp"
#include "profile.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace prkos::construction {
double lobePhase(const Lobes& lobes, double t, bool right) {
    const double along = (t - .07) / .86;
    return (along + .19 * along * (1 - along)) * lobes.count +
           (right ? .5 : -.5) * lobes.offset * std::sin(std::numbers::pi * along);
}
constexpr double pi = std::numbers::pi;
double width(const Recipe& r, double t) {
    // A quadratic Bezier controls the width of an elliptical section.
    const auto& w = r.widths;
    return r.radius * std::lerp(std::lerp(w[0], w[1], t), std::lerp(w[1], w[2], t), t);
}
namespace {
// Incisions need samples along the leaf, not extra points around each cross section.
int longitudinal(const Recipe& r, int n) {
    if (r.lobes.depth == 0 || std::ranges::find(r.order, Modifier::Lobes) == r.order.end()) {
        return n;
    }
    return std::max(n, r.lobes.count * (n >= 32 ? 20 : 8));
}
Patch profile(const Recipe& r, int n) {
    std::vector<Vec2> outline;
    const int steps = longitudinal(r, n);
    for (int i = 0; i <= steps; ++i) {
        double angle = pi * i / steps, t = (1 - std::cos(angle)) * .5;
        outline.push_back({r.length * t, i == steps ? 0 : width(r, t) * std::sin(angle)});
    }
    return revolve({}, {0, 1, 0}, {1, 0, 0}, outline, n, rigid(0));
}
Patch sections(const Recipe& r, int n) {
    std::vector<Ring> rings;
    const int steps = longitudinal(r, n);
    for (int i = 0; i <= steps; ++i) {
        const double t = double(i) / steps, a = width(r, t);
        rings.push_back({ellipse({0, t * r.length, 0}, {a, 0, 0}, {0, 0, -a}, n), rigid(0)});
    }
    return loft(rings, 0, 0);
}
Patch ellipsoid(const Recipe& r, int n) {
    auto p = sphere({0, 0, 0}, r.radius, {0, 1, 0}, n, longitudinal(r, n), rigid(0));
    for (auto& q : p.points) {
        q.y = (q.y / r.radius + 1) * .5 * r.length;
    }
    return p;
}
} // namespace
void ruffle(Vec3& p, const Recipe& r, double t, bool fine) {
    // Sample the same displacement on both faces. The base is fixed, even for an open loft.
    const auto& d = r.ruffle;
    const double x = p.x / r.radius;
    const double phase = d.phase * pi / 180;
    const double fan = x / (.55 + t);
    const double broad = std::sin(7 * fan + phase + 1.6 * t);
    const double fineFold = fine ? .29 * std::sin(14 * fan - phase - 2 * t) : 0;
    const double edge = std::sin(14 * t + phase + 1.3 * x) + (fine ? .38 * std::sin(29 * t - phase - x) : 0);
    p.z += r.radius * t * d.folds * .24 * (broad + fineFold);
    p.x *= 1 + t * (.11 * d.edge * edge + .14 * d.asymmetry * std::tanh(x));
}
double lobeWidth(const Lobes& lobes, double t, bool right, bool fine) {
    // Phase is measured in fractions of a repeat. Keep the stalk and tip uncut.
    if (t <= .07 || t >= .93 || lobes.depth == 0) {
        return 1;
    }
    // Give the terminal lobe more space. Fade the stagger at both ends so a
    // single deep cut cannot reach the stalk, even at the maximum offset.
    const double along = (t - .07) / .86;
    const double cycle = lobePhase(lobes, t, right);
    if (cycle <= 0 || cycle >= lobes.count) {
        return 1;
    }
    const double u = cycle - std::floor(cycle);
    const double wave = std::sin(pi * u);
    // A steeper trailing edge gives each lobe a directional sweep. The reduced
    // silhouette keeps only the broad variation and omits the narrow notch.
    const double cut = std::sin(pi * (u + (fine ? .21 : .08) * wave));
    const double envelope = .38 + .62 * std::sin(pi * along);
    return 1 - lobes.depth * envelope * cut * cut * (fine ? 1 : .67);
}
namespace {
Sweep sweep(const Recipe& r, int n) {
    double pixels = n <= 16 ? 200 : n <= 32 ? 400 : n <= 48 ? 800 : n <= 64 ? 1600 : 3200;
    return splineSurface(r, pixels, n <= 16 ? 1. : n <= 48 ? .5 : .25);
}
Patch spline(const Recipe& r, int n) {
    return sweep(r, n).mesh;
}
void deform(Patch& patch, const Recipe& r, int resolution) {
    for (auto& p : patch.points) {
        const double t = p.y / r.length, a = t * r.twist * pi / 180;
        double midrib = 0;
        const double radius = std::hypot(p.x, p.z);
        const double fold = r.anatomy.type != Venation::None && radius > 1e-8
                                ? r.anatomy.fold * p.x * p.x / radius * std::sin(pi * t)
                                : 0;
        bool folded = false;
        for (auto op : r.order) {
            if (op == Modifier::Lobes) {
                const double x = p.x - midrib;
                p.x = midrib + x * lobeWidth(r.lobes, t, x > 0, resolution >= 32);
            }
            if (op == Modifier::Ruffle) {
                ruffle(p, r, t, resolution >= 32);
            }
            if (op == Modifier::Depth) {
                p.z = p.z * r.depth + fold;
                folded = true;
            }
            if (op == Modifier::Bend) {
                p.x += r.bend * t * t;
                midrib += r.bend * t * t;
            }
            if (op == Modifier::Twist) {
                double x = p.x, z = p.z;
                p.x = x * std::cos(a) - z * std::sin(a);
                p.z = x * std::sin(a) + z * std::cos(a);
                midrib *= std::cos(a);
            }
        }
        if (!folded) {
            p.z += fold;
        }
    }
}
model::Model build(Generator generate, const Recipe& r, const Material& m, int count) {
    ModelBuilder builder(r.geometry);
    builder.joint("root", -1, {});
    if (generate == spline) {
        auto surface = sweep(r, count);
        builder.add(surface.mesh,
                    builder.material(m.id, 0xffffff, m.roughness, m.metallic, 0, r.layers.opacity), r.crease,
                    surface.uv);
        auto result = builder.finish();
        result.materials.front().doubleSided = !surface.closed;
        return result;
    }
    auto p = generate(r, count);
    std::vector<Vec2> uv;
    if (r.anatomy.type != Venation::None || !r.stack.empty()) {
        // Ring coordinates survive every subsequent twist, crease split and incision.
        uv.reserve(p.points.size());
        for (auto& point : p.points) {
            double radius = std::hypot(point.x, point.z);
            double x = radius > 1e-8 ? point.x / radius : 0.;
            double t = point.y / r.length;
            uv.push_back({.5 + .5 * x, t});
        }
    }
    deform(p, r, count);
    builder.add(p, builder.material(m.id, 0xffffff, m.roughness, m.metallic, 0, r.layers.opacity), r.crease,
                uv);
    auto result = builder.finish();
    if (result.vertices.empty()) {
        throw std::invalid_argument("Empty construction");
    }
    constexpr int size = 128;
    // Wide profiles can extend beyond the nominal radius. Fit the pigment map to both sides.
    double span = r.radius;
    if (r.layers.spot > 0 || r.layers.veins > 0) {
        span *= std::max(1., std::ranges::max(r.widths));
    }
    for (auto& v : result.vertices) {
        if (!uv.empty()) {
            v.tangent = {};
            continue;
        }
        double t = std::clamp(v.position[1] / r.length, 0., 1.);
        double u = std::clamp(.5 + (v.position[0] - r.bend * t * t) / (2 * span), 0., 1.);
        v.uv = {float((.5 + u * (size - 1)) / size), float((.5 + t * (size - 1)) / size)};
        v.tangent = {};
    }
    model::computeTangents(result);
    return result;
}
std::vector<FlatVertex> flatten(const model::Model& model, const Material& m, const Recipe& r,
                                const Tone& tone) {
    struct Face {
        float depth;
        size_t index;
        bool reverse;
    };
    std::vector<Face> faces;
    auto vertex = [&](size_t k) -> const model::Vertex& { return model.vertices[model.indices[k]]; };
    for (size_t i = 0; i < model.indices.size(); i += 3) {
        const auto& a = vertex(i).position;
        const auto& b = vertex(i + 1).position;
        const auto& c = vertex(i + 2).position;
        double area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
        if (area > 0 || (area < 0 && model.materials[0].doubleSided)) {
            faces.push_back({a[2] + b[2] + c[2], i, area < 0});
        }
    }
    std::stable_sort(faces.begin(), faces.end(), [](auto a, auto b) { return a.depth < b.depth; });
    std::vector<FlatVertex> result;
    result.reserve(faces.size() * 3);
    for (auto face : faces) {
        for (int j = 0; j < 3; ++j) {
            const auto& v = vertex(face.index + (face.reverse ? 2 - j : j));
            auto colour = surfaceColour(m, r, tone, v.uv[0], v.uv[1]);
            auto n = v.normal;
            if (face.reverse) {
                for (auto& x : n) {
                    x = -x;
                }
            }
            const float amount = .55f + .55f * std::max(0.f, -.4f * n[0] + .5f * n[1] + .76f * n[2]);
            for (auto& c : colour) {
                c = std::min(1.f, c * amount);
            }
            result.push_back({{v.position[0], v.position[1]}, colour});
        }
    }
    return result;
}
} // namespace
Vec2 handle(const Recipe& r, int index) {
    const double t = index * .5;
    return {r.bend * t * t + r.radius * r.widths.at(index), t * r.length};
}
Library::Library() {
    registerShape("profile", profile);
    registerShape("loft", sections);
    registerShape("ellipsoid", ellipsoid);
    registerShape("splineSurface", spline);
}
void Library::registerShape(std::string name, Generator buildShape) {
    if (!buildShape || name.empty() || std::ranges::find(shapes, name, &Entry::id) != shapes.end()) {
        throw std::invalid_argument("Invalid or duplicate construction: " + name);
    }
    shapes.push_back({std::move(name), buildShape});
}
void Library::validate(const Recipe& r, std::span<const Material> materials) const {
    if (std::ranges::find(shapes, r.geometry, &Entry::id) == shapes.end() ||
        std::ranges::find(materials, r.material, &Material::id) == materials.end()) {
        throw std::invalid_argument("Unknown shape or material");
    }
    validateParameters(r);
}
void validateParameters(const Recipe& r) {
    validateSpline(r.spline);
    auto within = [](double x, double lo, double hi) { return lo <= x && x <= hi; };
    const auto& a = r.anatomy;
    if (int(a.type) < 0 || a.type > Venation::Parallel || a.branches < 1 || a.branches > 24 ||
        !within(a.sweep, 0, 1) || !within(a.curvature, -1, 1) || !within(a.fold, -.5, .5) ||
        r.stack.size() > 32) {
        throw std::invalid_argument("Invalid anatomy or material stack");
    }
    for (const auto& l : r.stack) {
        if (int(l.channel) < 0 || l.channel > Channel::Occlusion || int(l.mask) < 0 ||
            l.mask > Mask::Fibres || int(l.blend) < 0 || l.blend > Blend::Overlay ||
            !within(l.strength, 0, 1) || !within(l.reach, .01f, 1) ||
            !std::ranges::all_of(l.value, [&](float v) { return within(v, 0, 1); })) {
            throw std::invalid_argument("Invalid material layer");
        }
    }
    if (r.order.size() > 5) {
        throw std::invalid_argument("Too many modifiers");
    }
    for (auto op : r.order) {
        if (int(op) < 0 || int(op) > int(Modifier::Lobes) || std::ranges::count(r.order, op) != 1) {
            throw std::invalid_argument("Invalid modifier stack");
        }
    }
    if (r.lobes.count < 1 || r.lobes.count > 8 || !within(r.lobes.depth, 0, .9f) ||
        !within(r.lobes.offset, -.5f, .5f)) {
        throw std::invalid_argument("Invalid leaf lobes");
    }
    const auto& d = r.ruffle;
    if (!within(d.folds, 0, 1) || !within(d.edge, 0, 1) || !within(d.asymmetry, -1, 1) ||
        !within(d.phase, 0, 360)) {
        throw std::invalid_argument("Invalid ruffle parameters");
    }
    if (!within(r.layers.opacity, .05f, 1) || !within(r.layers.spot, 0, 1) ||
        !within(r.layers.reach, .05f, 1) || !within(r.layers.veins, 0, 1) ||
        !std::ranges::all_of(r.layers.colour, [&](float v) { return within(v, 0, 1); })) {
        throw std::invalid_argument("Invalid pigment layers");
    }
    if (!within(r.length, .1, 2) || !within(r.radius, .02, .7) || !within(r.depth, .05, 1) ||
        !within(r.bend, -.7, .7) || !within(r.twist, -180, 180) || !within(r.crease, 0, 180) ||
        !within(r.gradient, 0, 1) || !within(r.grain, 0, 1) ||
        !std::ranges::all_of(r.widths, [&](double v) { return within(v, .05, 1.8); })) {
        throw std::invalid_argument("Construction parameter outside its range");
    }
}
Prepared Library::prepare(const Recipe& r, std::span<const Material> materials, const Tone& tone,
                          int resolution, bool includeMaps) const {
    validate(r, materials);
    if (resolution < 16 || resolution > 80) {
        throw std::invalid_argument("Surface resolution outside 16 to 80");
    }
    if (tone.pixels.size() != size_t(tone.width) * tone.height) {
        throw std::invalid_argument("Invalid tone map");
    }
    auto generate = std::ranges::find(shapes, r.geometry, &Entry::id)->build;
    const auto& m = *std::ranges::find(materials, r.material, &Material::id);
    Prepared result;
    result.full = build(generate, r, m, resolution);
    result.reduced = build(generate, r, m, 16);
    if (includeMaps) {
        auto maps = bake(r, materials, tone, 128);
        for (auto* mesh : {&result.full, &result.reduced}) {
            auto& out = mesh->materials[0];
            const auto& src = maps.materials[0];
            out.baseColourImage = src.baseColourImage;
            out.normalImage = src.normalImage;
            out.metallicRoughnessImage = src.metallicRoughnessImage;
            if (out.metallicRoughnessImage >= 0) {
                out.roughness = 1;
            }
        }
        result.full.images = maps.images;
        result.reduced.images = std::move(maps.images);
    }
    result.projected = flatten(result.reduced, m, r, tone);
    return result;
}
} // namespace prkos::construction
