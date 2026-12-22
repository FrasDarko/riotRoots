#include "prkos/procgen/construction/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>

namespace prkos::construction {
namespace {
constexpr double pi = std::numbers::pi;

Vec3 centroid(std::span<const Vec3> points) {
    Vec3 sum;
    for (const Vec3& p : points) {
        sum = sum + p;
    }
    return sum * (1.0 / static_cast<double>(points.size()));
}

// Any unit vector at right angles to unit `n`.
Vec3 across(Vec3 n) {
    const Vec3 other = std::abs(n.x) < 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    return math::normalized(math::cross(other, n));
}

// A tube through rings of points (all of one count), optionally closed by a point at either end.
// Triangles run (ring i, k) -> (i, k+1) -> (i+1, k+1); the caller orients the result.
Patch tube(const std::vector<std::vector<Vec3>>& rings, const std::vector<Influence>& influences,
           std::optional<Vec3> startApex, const Influence& startWeight, std::optional<Vec3> endApex,
           const Influence& endWeight) {
    Patch p;
    const std::size_t m = rings.front().size();
    std::vector<std::uint32_t> first(rings.size());
    for (std::size_t i = 0; i < rings.size(); ++i) {
        first[i] = static_cast<std::uint32_t>(p.points.size());
        for (const Vec3& q : rings[i]) {
            p.point(q, influences[i]);
        }
    }
    const auto at = [&](std::size_t i, std::size_t k) {
        return first[i] + static_cast<std::uint32_t>(k % m);
    };
    for (std::size_t i = 0; i + 1 < rings.size(); ++i) {
        for (std::size_t k = 0; k < m; ++k) {
            p.quad(at(i, k), at(i, k + 1), at(i + 1, k + 1), at(i + 1, k));
        }
    }
    if (startApex) {
        const std::uint32_t apex = p.point(*startApex, startWeight);
        for (std::size_t k = 0; k < m; ++k) {
            p.triangle(apex, at(0, k + 1), at(0, k));
        }
    }
    if (endApex) {
        const std::size_t last = rings.size() - 1;
        const std::uint32_t apex = p.point(*endApex, endWeight);
        for (std::size_t k = 0; k < m; ++k) {
            p.triangle(at(last, k), at(last, k + 1), apex);
        }
    }
    return p;
}

// Orient an open tube outward: its walls should face away from the line through its rings' centres.
void orientTube(Patch& p, const std::vector<std::vector<Vec3>>& rings) {
    double sum = 0;
    const std::size_t m = rings.front().size();
    for (std::size_t i = 0; i + 1 < rings.size(); ++i) {
        const Vec3 c = (centroid(rings[i]) + centroid(rings[i + 1])) * 0.5;
        for (std::size_t k = 0; k < m; ++k) {
            const Vec3 a = rings[i][k];
            const Vec3 b = rings[i][(k + 1) % m];
            const Vec3 d = rings[i + 1][k];
            sum += math::dot(math::cross(b - a, d - a), (a + b + d) * (1.0 / 3) - c);
        }
    }
    if (sum < 0) {
        p.flip();
    }
}
} // namespace

Influence rigid(int joint) {
    Influence w;
    w.joints[0] = joint;
    return w;
}

Influence blend(int a, int b, double toB) {
    toB = std::clamp(toB, 0.0, 1.0);
    if (toB <= 0 || a == b) {
        return rigid(a);
    }
    if (toB >= 1) {
        return rigid(b);
    }
    Influence w;
    w.joints = {a, b, 0, 0};
    w.weights = {1 - toB, toB, 0, 0};
    return w;
}

std::uint32_t Patch::point(Vec3 p, const Influence& w) {
    points.push_back(p);
    influences.push_back(w);
    return static_cast<std::uint32_t>(points.size() - 1);
}

void Patch::triangle(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    triangles.push_back({a, b, c});
}

void Patch::quad(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
    triangle(a, b, c);
    triangle(a, c, d);
}

void Patch::flip() {
    for (auto& t : triangles) {
        std::swap(t[1], t[2]);
    }
}

void Patch::append(const Patch& other) {
    const auto base = static_cast<std::uint32_t>(points.size());
    points.insert(points.end(), other.points.begin(), other.points.end());
    influences.insert(influences.end(), other.influences.begin(), other.influences.end());
    for (const auto& t : other.triangles) {
        triangles.push_back({t[0] + base, t[1] + base, t[2] + base});
    }
}

void orientOutward(Patch& patch) {
    if (patch.points.empty()) {
        return;
    }
    // The enclosed volume, measured from the patch's centroid so that its size does not drown the sum.
    const Vec3 c = centroid(patch.points);
    double volume = 0;
    for (const auto& t : patch.triangles) {
        volume +=
            math::dot(patch.points[t[0]] - c, math::cross(patch.points[t[1]] - c, patch.points[t[2]] - c));
    }
    if (volume < 0) {
        patch.flip();
    }
}

std::vector<Vec3> ellipse(Vec3 centre, Vec3 a, Vec3 b, int count) {
    std::vector<Vec3> out(static_cast<std::size_t>(count));
    for (int k = 0; k < count; ++k) {
        const double f = 2 * pi * k / count;
        out[static_cast<std::size_t>(k)] = centre + a * std::cos(f) + b * std::sin(f);
    }
    return out;
}

Patch loft(std::span<const Ring> rings, double startDome, double endDome, int domeRings) {
    std::vector<std::vector<Vec3>> points;
    std::vector<Influence> influences;
    // A dome: rings drawn in toward the end's centre on a quarter ellipse, to its apex `height` beyond it.
    const auto dome = [&](const Ring& end, const Ring& next, double height, bool before) {
        const Vec3 c = centroid(end.points);
        const Vec3 out = math::normalized(c - centroid(next.points));
        std::vector<std::vector<Vec3>> made;
        for (int j = domeRings; j >= 1; --j) {
            const double th = 0.5 * pi * j / (domeRings + 1);
            std::vector<Vec3> ring;
            for (const Vec3& q : end.points) {
                ring.push_back(c + (q - c) * std::cos(th) + out * (height * std::sin(th)));
            }
            made.push_back(std::move(ring));
        }
        if (!before) {
            std::reverse(made.begin(), made.end());
        }
        return std::pair{made, c + out * height};
    };

    std::optional<Vec3> startApex;
    std::optional<Vec3> endApex;
    if (startDome >= 0) {
        auto [made, apex] = dome(rings.front(), rings[1], startDome, true);
        for (auto& r : made) {
            points.push_back(std::move(r));
            influences.push_back(rings.front().influence);
        }
        startApex = apex;
    }
    for (const Ring& r : rings) {
        points.push_back(r.points);
        influences.push_back(r.influence);
    }
    if (endDome >= 0) {
        auto [made, apex] = dome(rings.back(), rings[rings.size() - 2], endDome, false);
        for (auto& r : made) {
            points.push_back(std::move(r));
            influences.push_back(rings.back().influence);
        }
        endApex = apex;
    }
    Patch p = tube(points, influences, startApex, rings.front().influence, endApex, rings.back().influence);
    if (startApex && endApex) {
        orientOutward(p);
    } else {
        orientTube(p, points);
    }
    return p;
}

Patch revolve(Vec3 origin, Vec3 axis, Vec3 across0, std::span<const Vec2> profile, int around,
              const Influence& w, double squash) {
    const Vec3 b = math::cross(axis, across0) * squash;
    std::vector<std::vector<Vec3>> rings;
    std::optional<Vec3> startApex;
    std::optional<Vec3> endApex;
    for (std::size_t i = 0; i < profile.size(); ++i) {
        const Vec3 c = origin + axis * profile[i].x;
        const double r = profile[i].y;
        if (r <= 0 && i == 0) {
            startApex = c;
        } else if (r <= 0 && i + 1 == profile.size()) {
            endApex = c;
        } else {
            rings.push_back(ellipse(c, across0 * r, b * r, around));
        }
    }
    Patch p = tube(rings, std::vector<Influence>(rings.size(), w), startApex, w, endApex, w);
    if (startApex && endApex) {
        orientOutward(p);
    } else {
        orientTube(p, rings);
    }
    return p;
}

Patch sphere(Vec3 centre, double r, Vec3 axis, int around, int bands, const Influence& w) {
    std::vector<Vec2> profile;
    for (int i = 0; i <= bands; ++i) {
        const double th = pi * i / bands;
        profile.push_back({-r * std::cos(th), i == 0 || i == bands ? 0 : r * std::sin(th)});
    }
    return revolve(centre, axis, across(axis), profile, around, w);
}

Patch capsule(Vec3 a, Vec3 b, double ra, double rb, int around, const Influence& w) {
    const Vec3 d = b - a;
    const double len = math::length(d);
    const Vec3 axis = len > 1e-12 ? d * (1 / len) : Vec3{0, 1, 0};
    std::vector<Vec2> profile;
    constexpr int quarter = 3;
    // A hemisphere at each end, the frustum between their equators.
    for (int j = 0; j <= quarter; ++j) {
        const double th = 0.5 * pi * j / quarter;
        profile.push_back({-ra * std::cos(th), j == 0 ? 0 : ra * std::sin(th)});
    }
    for (int j = 0; j <= quarter; ++j) {
        const double th = 0.5 * pi * j / quarter;
        profile.push_back({len + rb * std::sin(th), j == quarter ? 0 : rb * std::cos(th)});
    }
    return revolve(a, axis, across(axis), profile, around, w);
}

Patch torus(Vec3 centre, Vec3 normal, double major, double minor, int around, int tube, const Influence& w) {
    const Vec3 n = math::normalized(normal);
    const Vec3 u = across(n);
    const Vec3 v = math::cross(n, u);
    Patch p;
    const auto at = [&](int i, int j) {
        return static_cast<std::uint32_t>((i % around) * tube + (j % tube));
    };
    for (int i = 0; i < around; ++i) {
        const double a = 2 * pi * i / around;
        const Vec3 radial = u * std::cos(a) + v * std::sin(a);
        for (int j = 0; j < tube; ++j) {
            const double b = 2 * pi * j / tube;
            p.point(centre + radial * (major + minor * std::cos(b)) + n * (minor * std::sin(b)), w);
        }
    }
    for (int i = 0; i < around; ++i) {
        for (int j = 0; j < tube; ++j) {
            p.quad(at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1));
        }
    }
    orientOutward(p);
    return p;
}

Patch hull(std::span<const Vec3> points, std::span<const Influence> influences) {
    struct Face {
        std::array<int, 3> v;
        Vec3 n;
        double d = 0;
        bool alive = true;
    };
    const int n = static_cast<int>(points.size());
    if (n < 4) {
        return {};
    }
    Vec3 lo = points[0];
    Vec3 hi = points[0];
    for (const Vec3& p : points) {
        for (std::size_t k = 0; k < 3; ++k) {
            lo[k] = std::min(lo[k], p[k]);
            hi[k] = std::max(hi[k], p[k]);
        }
    }
    // Points closer than this to a face's plane count as on it: rings of points in one plane stay a face.
    const double eps = 1e-9 * (1 + math::length(hi - lo));

    std::vector<Face> faces;
    const auto make = [&](int a, int b, int c, int opposite) {
        Face f{{a, b, c}, {}, 0, true};
        f.n = math::cross(points[static_cast<std::size_t>(b)] - points[static_cast<std::size_t>(a)],
                          points[static_cast<std::size_t>(c)] - points[static_cast<std::size_t>(a)]);
        const double len = math::length(f.n);
        f.n = len > 0 ? f.n * (1 / len) : Vec3{};
        f.d = math::dot(f.n, points[static_cast<std::size_t>(a)]);
        if (opposite >= 0 && math::dot(f.n, points[static_cast<std::size_t>(opposite)]) - f.d > 0) {
            std::swap(f.v[1], f.v[2]);
            f.n = f.n * -1;
            f.d = -f.d;
        }
        faces.push_back(f);
    };

    // A first tetrahedron of extreme points.
    int i0 = 0;
    for (int i = 1; i < n; ++i) {
        if (points[static_cast<std::size_t>(i)].x < points[static_cast<std::size_t>(i0)].x) {
            i0 = i;
        }
    }
    const auto farthest = [&](auto distance) {
        int best = -1;
        double most = eps;
        for (int i = 0; i < n; ++i) {
            const double d = distance(points[static_cast<std::size_t>(i)]);
            if (d > most) {
                most = d;
                best = i;
            }
        }
        return best;
    };
    const Vec3 p0 = points[static_cast<std::size_t>(i0)];
    const int i1 = farthest([&](Vec3 p) { return math::length(p - p0); });
    if (i1 < 0) {
        return {};
    }
    const Vec3 e = math::normalized(points[static_cast<std::size_t>(i1)] - p0);
    const int i2 = farthest([&](Vec3 p) { return math::length(math::cross(p - p0, e)); });
    if (i2 < 0) {
        return {};
    }
    const Vec3 pn = math::normalized(
        math::cross(points[static_cast<std::size_t>(i1)] - p0, points[static_cast<std::size_t>(i2)] - p0));
    const int i3 = farthest([&](Vec3 p) { return std::abs(math::dot(p - p0, pn)); });
    if (i3 < 0) {
        return {};
    }
    make(i0, i1, i2, i3);
    make(i0, i3, i1, i2);
    make(i1, i3, i2, i0);
    make(i0, i2, i3, i1);

    // Each further point replaces the faces it sees by a fan from the horizon to it.
    for (int i = 0; i < n; ++i) {
        if (i == i0 || i == i1 || i == i2 || i == i3) {
            continue;
        }
        const Vec3 p = points[static_cast<std::size_t>(i)];
        std::set<std::pair<int, int>> edges;
        bool sees = false;
        for (Face& f : faces) {
            if (f.alive && math::dot(f.n, p) - f.d > eps) {
                f.alive = false;
                sees = true;
                for (int k = 0; k < 3; ++k) {
                    edges.insert(
                        {f.v[static_cast<std::size_t>(k)], f.v[static_cast<std::size_t>((k + 1) % 3)]});
                }
            }
        }
        if (!sees) {
            continue;
        }
        for (const auto& [a, b] : edges) {
            if (!edges.contains({b, a})) {
                make(a, b, i, -1);
            }
        }
    }

    Patch out;
    std::vector<int> index(static_cast<std::size_t>(n), -1);
    const auto use = [&](int v) {
        if (index[static_cast<std::size_t>(v)] < 0) {
            index[static_cast<std::size_t>(v)] = static_cast<int>(
                out.point(points[static_cast<std::size_t>(v)], influences[static_cast<std::size_t>(v)]));
        }
        return static_cast<std::uint32_t>(index[static_cast<std::size_t>(v)]);
    };
    for (const Face& f : faces) {
        if (f.alive) {
            const std::uint32_t a = use(f.v[0]);
            const std::uint32_t b = use(f.v[1]);
            const std::uint32_t c = use(f.v[2]);
            out.triangle(a, b, c);
        }
    }
    return out;
}

void prism(std::span<const Vec2> profile, Vec3 origin, Vec3 u, Vec3 v, double w0, double w1,
           const Influence& w, Patch& sides, Patch& face) {
    const Vec3 n = math::cross(u, v);
    const auto at = [&](Vec2 q, double depth) { return origin + u * q.x + v * q.y + n * depth; };
    const auto m = static_cast<std::uint32_t>(profile.size());
    const std::uint32_t base = static_cast<std::uint32_t>(sides.points.size());
    for (const Vec2 q : profile) {
        sides.point(at(q, w0), w);
    }
    for (const Vec2 q : profile) {
        sides.point(at(q, w1), w);
    }
    for (std::uint32_t k = 0; k < m; ++k) {
        const std::uint32_t k1 = (k + 1) % m;
        sides.quad(base + k, base + k1, base + m + k1, base + m + k);
    }
    // The face at w0 looks along -n: its fan runs the other way.
    for (std::uint32_t k = 1; k + 1 < m; ++k) {
        sides.triangle(base, base + k + 1, base + k);
    }
    const std::uint32_t f = static_cast<std::uint32_t>(face.points.size());
    for (const Vec2 q : profile) {
        face.point(at(q, w1), w);
    }
    for (std::uint32_t k = 1; k + 1 < m; ++k) {
        face.triangle(f, f + k, f + k + 1);
    }
}

ModelBuilder::ModelBuilder(std::string name) {
    model_.name = std::move(name);
}

int ModelBuilder::joint(std::string name, int parent, Vec3 pivot) {
    model::Joint j;
    j.name = std::move(name);
    j.parent = parent;
    j.bind = math::Affine::translation(pivot);
    j.inverseBind = math::Affine::translation(pivot * -1);
    model_.joints.push_back(std::move(j));
    return static_cast<int>(model_.joints.size() - 1);
}

int ModelBuilder::material(std::string name, std::uint32_t srgb, float roughness, float metallic,
                           float emission, float alpha) {
    model::Material m;
    m.name = std::move(name);
    const auto channel = [&](int shift) {
        return linearOf(static_cast<float>((srgb >> shift) & 0xff) / 255.f);
    };
    m.baseColour = {channel(16), channel(8), channel(0), alpha};
    m.roughness = roughness;
    m.metallic = metallic;
    m.emissive = {m.baseColour[0] * emission, m.baseColour[1] * emission, m.baseColour[2] * emission};
    m.alphaMode = alpha < 1 ? model::AlphaMode::Blend : model::AlphaMode::Opaque;
    model_.materials.push_back(std::move(m));
    indices_.emplace_back();
    return static_cast<int>(model_.materials.size() - 1);
}

void ModelBuilder::add(const Patch& patch, int material, double creaseDeg, std::span<const Vec2> uv) {
    if (!uv.empty() && uv.size() != patch.points.size()) {
        throw std::invalid_argument("UV count must match patch points");
    }
    const std::size_t faceCount = patch.triangles.size();
    std::vector<Vec3> area(faceCount);
    std::vector<Vec3> unit(faceCount);
    std::vector<std::vector<std::size_t>> around(patch.points.size());
    for (std::size_t t = 0; t < faceCount; ++t) {
        const auto& tri = patch.triangles[t];
        const Vec3 a = patch.points[tri[0]];
        // Twice the triangle's area along its normal: larger faces count for more.
        area[t] = math::cross(patch.points[tri[1]] - a, patch.points[tri[2]] - a);
        const double len = math::length(area[t]);
        unit[t] = len > 0 ? area[t] * (1 / len) : Vec3{};
        for (const std::uint32_t v : tri) {
            around[v].push_back(t);
        }
    }
    const double flat = std::cos(creaseDeg * pi / 180);
    // Each corner's normal: the faces round its point that meet its own face at less than the crease.
    // Corners of one point with the same normal share a vertex.
    std::vector<std::vector<std::pair<Vec3, std::uint32_t>>> made(patch.points.size());
    std::vector<std::uint32_t>& out = indices_[static_cast<std::size_t>(material)];
    for (std::size_t t = 0; t < faceCount; ++t) {
        if (unit[t] == Vec3{}) {
            continue; // degenerate: nothing to see
        }
        for (const std::uint32_t v : patch.triangles[t]) {
            Vec3 sum;
            for (const std::size_t other : around[v]) {
                if (math::dot(unit[other], unit[t]) >= flat - 1e-12) {
                    sum = sum + area[other];
                }
            }
            const double len = math::length(sum);
            const Vec3 n = len > 0 ? sum * (1 / len) : unit[t];
            std::uint32_t index = 0;
            bool found = false;
            for (const auto& [normal, vertex] : made[v]) {
                if (math::dot(normal, n) > 1 - 1e-9) {
                    index = vertex;
                    found = true;
                    break;
                }
            }
            if (!found) {
                model::Vertex vertex;
                if (!uv.empty()) {
                    vertex.uv = {float(uv[v].x), float(uv[v].y)};
                }
                const Vec3 p = patch.points[v];
                vertex.position = {static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)};
                vertex.normal = {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)};
                const Influence& w = patch.influences[v];
                double total = 0;
                for (std::size_t k = 0; k < 4; ++k) {
                    total += w.weights[k];
                }
                for (std::size_t k = 0; k < 4; ++k) {
                    vertex.joints[k] = static_cast<std::uint8_t>(w.weights[k] > 0 ? w.joints[k] : 0);
                    vertex.weights[k] = static_cast<float>(w.weights[k] / total);
                }
                index = static_cast<std::uint32_t>(model_.vertices.size());
                model_.vertices.push_back(vertex);
                made[v].push_back({n, index});
            }
            out.push_back(index);
        }
    }
}

model::Model ModelBuilder::finish() {
    model_.indices.clear();
    model_.parts.clear();
    for (std::size_t m = 0; m < indices_.size(); ++m) {
        if (indices_[m].empty()) {
            continue;
        }
        model::Part part;
        part.name = model_.materials[m].name;
        part.firstIndex = static_cast<std::uint32_t>(model_.indices.size());
        part.indexCount = static_cast<std::uint32_t>(indices_[m].size());
        part.material = static_cast<int>(m);
        model_.indices.insert(model_.indices.end(), indices_[m].begin(), indices_[m].end());
        model_.parts.push_back(part);
    }
    model::measure(model_);
    model::computeTangents(model_);
    return model_;
}

void setDown(model::Model& model) {
    const auto by = static_cast<float>(-model.lowest.y);
    for (model::Vertex& v : model.vertices) {
        v.position[1] += by;
    }
    for (model::Joint& j : model.joints) {
        j.bind.t.y += by;
        j.inverseBind = math::inverse(j.bind);
    }
    model::measure(model);
}

float linearOf(float srgb) {
    return srgb <= 0.04045f ? srgb / 12.92f : std::pow((srgb + 0.055f) / 1.055f, 2.4f);
}

double smooth01(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

} // namespace prkos::construction
