#include "prkos/procgen/construction/library.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace prkos::construction {
namespace {
constexpr double pi = std::numbers::pi;
double width(const Recipe& r, double t) {
    // A quadratic Bezier controls the width of an elliptical section.
    const auto& w = r.widths;
    return r.radius * std::lerp(std::lerp(w[0], w[1], t), std::lerp(w[1], w[2], t), t);
}
Patch profile(const Recipe& r, int n) {
    std::vector<Vec2> outline;
    for (int i = 0; i <= n; ++i) {
        double angle = pi * i / n, t = (1 - std::cos(angle)) * .5;
        outline.push_back({r.length * t, i == n ? 0 : width(r, t) * std::sin(angle)});
    }
    return revolve({}, {0, 1, 0}, {1, 0, 0}, outline, n, rigid(0));
}
Patch sections(const Recipe& r, int n) {
    std::vector<Ring> rings;
    for (int i = 0; i <= n; ++i) {
        const double t = double(i) / n, a = width(r, t);
        rings.push_back({ellipse({0, t * r.length, 0}, {a, 0, 0}, {0, 0, -a}, n), rigid(0)});
    }
    return loft(rings, 0, 0);
}
Patch ellipsoid(const Recipe& r, int n) {
    auto p = sphere({0, 0, 0}, r.radius, {0, 1, 0}, n, n, rigid(0));
    for (auto& q : p.points) {
        q.y = (q.y / r.radius + 1) * .5 * r.length;
    }
    return p;
}
void deform(Patch& patch, const Recipe& r) {
    for (auto& p : patch.points) {
        const double t = p.y / r.length, a = t * r.twist * pi / 180;
        for (auto op : r.order) {
            if (op == Modifier::Depth) {
                p.z *= r.depth;
            }
            if (op == Modifier::Bend) {
                p.x += r.bend * t * t;
            }
            if (op == Modifier::Twist) {
                double x = p.x, z = p.z;
                p.x = x * std::cos(a) - z * std::sin(a);
                p.z = x * std::sin(a) + z * std::cos(a);
            }
        }
    }
}
Colour sample(const Material& m, const Recipe& r, const Tone& tone, float u, float v) {
    float gain = 1;
    if (!tone.pixels.empty()) {
        const unsigned x = std::min(unsigned(u * tone.width), tone.width - 1);
        const unsigned y = std::min(unsigned(v * tone.height), tone.height - 1);
        gain += r.grain * (tone.pixels[y * tone.width + x] / 127.5f - 1);
    }
    Colour out{};
    for (int j = 0; j < 3; ++j) {
        out[j] = std::clamp(gain * std::lerp(m.base[j], m.tip[j], r.gradient * v), 0.f, 1.f);
    }
    return out;
}
model::Model build(Generator generate, const Recipe& r, const Material& m, const Tone& tone, int count) {
    ModelBuilder builder(r.geometry);
    builder.joint("root", -1, {});
    auto p = generate(r, count);
    deform(p, r);
    builder.add(p, builder.material(m.id, 0xffffff, m.roughness, m.metallic), r.crease);
    auto result = builder.finish();
    if (result.vertices.empty()) {
        throw std::invalid_argument("Empty construction");
    }
    constexpr int size = 128;
    model::Image texture{m.id, {}, size, size, true};
    texture.encoded.reserve(size * size * 4);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            auto c = sample(m, r, tone, float(x) / (size - 1), float(y) / (size - 1));
            for (float channel : c) {
                texture.encoded.push_back(std::uint8_t(channel * 255 + .5f));
            }
            texture.encoded.push_back(255);
        }
    }
    result.images.push_back(std::move(texture));
    result.materials[0].baseColourImage = 0;
    for (auto& v : result.vertices) {
        double t = std::clamp(v.position[1] / r.length, 0., 1.);
        double u = std::clamp(.5 + (v.position[0] - r.bend * t * t) / (2 * r.radius), 0., 1.);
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
    };
    std::vector<Face> faces;
    auto vertex = [&](size_t k) -> const model::Vertex& { return model.vertices[model.indices[k]]; };
    for (size_t i = 0; i < model.indices.size(); i += 3) {
        const auto& a = vertex(i).position;
        const auto& b = vertex(i + 1).position;
        const auto& c = vertex(i + 2).position;
        if ((b[0] - a[0]) * (c[1] - a[1]) > (c[0] - a[0]) * (b[1] - a[1])) {
            faces.push_back({a[2] + b[2] + c[2], i});
        }
    }
    std::stable_sort(faces.begin(), faces.end(), [](auto a, auto b) { return a.depth < b.depth; });
    std::vector<FlatVertex> result;
    result.reserve(faces.size() * 3);
    for (auto face : faces) {
        for (int j = 0; j < 3; ++j) {
            const auto& v = vertex(face.index + j);
            auto colour = sample(m, r, tone, v.uv[0], v.uv[1]);
            auto n = v.normal;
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
    auto within = [](double x, double lo, double hi) { return lo <= x && x <= hi; };
    if (r.order.size() > 3) {
        throw std::invalid_argument("Too many modifiers");
    }
    for (auto op : r.order) {
        if (int(op) < 0 || int(op) > 2 || std::ranges::count(r.order, op) != 1) {
            throw std::invalid_argument("Invalid modifier stack");
        }
    }
    if (!within(r.length, .1, 2) || !within(r.radius, .02, .7) || !within(r.depth, .05, 1) ||
        !within(r.bend, -.7, .7) || !within(r.twist, -180, 180) || !within(r.crease, 0, 180) ||
        !within(r.gradient, 0, 1) || !within(r.grain, 0, 1) ||
        !std::ranges::all_of(r.widths, [&](double v) { return within(v, .05, 1.8); })) {
        throw std::invalid_argument("Construction parameter outside its range");
    }
}
Prepared Library::prepare(const Recipe& r, std::span<const Material> materials, const Tone& tone,
                          int resolution) const {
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
    result.full = build(generate, r, m, tone, resolution);
    result.reduced = build(generate, r, m, tone, 16);
    result.projected = flatten(result.reduced, m, r, tone);
    return result;
}
} // namespace prkos::construction
