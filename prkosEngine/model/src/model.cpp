#include "prkos/model/model.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace prkos::model {
namespace {
using math::Vec3;

Vec3 vec(const std::array<float, 3>& a) {
    return {a[0], a[1], a[2]};
}
std::array<float, 3> arr(Vec3 v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}
// Any unit vector at right angles to `n`.
Vec3 across(Vec3 n) {
    const Vec3 other = std::abs(n.x) < 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    return math::normalized(math::cross(other, n));
}
} // namespace

math::Quat Joint::rotationAt(double phase) const {
    if (rotations.empty()) {
        return {};
    }
    const auto right = std::lower_bound(rotations.begin(), rotations.end(), phase,
                                        [](const RotationKey& key, double t) { return key.phase < t; });
    if (right == rotations.begin()) {
        return right->rotation;
    }
    if (right == rotations.end()) {
        return rotations.back().rotation;
    }
    const auto& left = *(right - 1);
    return math::slerp(left.rotation, right->rotation, (phase - left.phase) / (right->phase - left.phase));
}

int Model::findJoint(std::string_view wanted) const {
    for (std::size_t i = 0; i < joints.size(); ++i) {
        if (joints[i].name == wanted) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

JointMatrix toJointMatrix(const math::Affine& m) {
    const auto f = [](double v) { return static_cast<float>(v); };
    return {f(m.x.x), f(m.y.x), f(m.z.x), f(m.t.x), f(m.x.y), f(m.y.y),
            f(m.z.y), f(m.t.y), f(m.x.z), f(m.y.z), f(m.z.z), f(m.t.z)};
}

Palette restPalette(const Model& model) {
    return Palette(model.joints.size(), toJointMatrix({}));
}

Palette paletteFor(const Model& model, const std::vector<math::Affine>& world) {
    Palette palette(model.joints.size());
    for (std::size_t i = 0; i < palette.size(); ++i) {
        palette[i] = toJointMatrix(world[i] * model.joints[i].inverseBind);
    }
    return palette;
}

Vec3 skinned(const Model& model, const Palette& palette, std::size_t vertex) {
    const Vertex& v = model.vertices[vertex];
    Vec3 out;
    for (std::size_t k = 0; k < 4; ++k) {
        const double w = v.weights[k];
        if (w == 0) {
            continue;
        }
        const JointMatrix& m = palette[v.joints[k]];
        const double x = v.position[0];
        const double y = v.position[1];
        const double z = v.position[2];
        out = out + Vec3{m[0] * x + m[1] * y + m[2] * z + m[3], m[4] * x + m[5] * y + m[6] * z + m[7],
                         m[8] * x + m[9] * y + m[10] * z + m[11]} *
                        w;
    }
    return out;
}

void measure(Model& model) {
    if (model.vertices.empty()) {
        model.lowest = model.highest = {};
        return;
    }
    const double inf = std::numeric_limits<double>::infinity();
    Vec3 lo{inf, inf, inf};
    Vec3 hi{-inf, -inf, -inf};
    for (const Vertex& v : model.vertices) {
        for (std::size_t k = 0; k < 3; ++k) {
            lo[k] = std::min(lo[k], static_cast<double>(v.position[k]));
            hi[k] = std::max(hi[k], static_cast<double>(v.position[k]));
        }
    }
    model.lowest = lo;
    model.highest = hi;
}

void computeNormals(Model& model) {
    std::vector<Vec3> sum(model.vertices.size());
    for (std::size_t i = 0; i + 2 < model.indices.size(); i += 3) {
        const std::uint32_t a = model.indices[i];
        const std::uint32_t b = model.indices[i + 1];
        const std::uint32_t c = model.indices[i + 2];
        const Vec3 pa = vec(model.vertices[a].position);
        // The cross product's length is twice the triangle's area: larger faces count for more.
        const Vec3 n =
            math::cross(vec(model.vertices[b].position) - pa, vec(model.vertices[c].position) - pa);
        sum[a] = sum[a] + n;
        sum[b] = sum[b] + n;
        sum[c] = sum[c] + n;
    }
    for (std::size_t i = 0; i < sum.size(); ++i) {
        model.vertices[i].normal =
            arr(math::length(sum[i]) > 1e-20 ? math::normalized(sum[i]) : Vec3{0, 0, 1});
    }
}

void computeTangents(Model& model) {
    std::vector<Vec3> along(model.vertices.size());
    std::vector<Vec3> up(model.vertices.size());
    for (std::size_t i = 0; i + 2 < model.indices.size(); i += 3) {
        const std::array<std::uint32_t, 3> t{model.indices[i], model.indices[i + 1], model.indices[i + 2]};
        const Vertex& a = model.vertices[t[0]];
        const Vertex& b = model.vertices[t[1]];
        const Vertex& c = model.vertices[t[2]];
        const Vec3 e1 = vec(b.position) - vec(a.position);
        const Vec3 e2 = vec(c.position) - vec(a.position);
        const double u1 = b.uv[0] - a.uv[0];
        const double v1 = b.uv[1] - a.uv[1];
        const double u2 = c.uv[0] - a.uv[0];
        const double v2 = c.uv[1] - a.uv[1];
        const double det = u1 * v2 - u2 * v1;
        if (std::abs(det) < 1e-20) {
            continue;
        }
        const Vec3 s = (e1 * v2 - e2 * v1) * (1 / det);
        const Vec3 r = (e2 * u1 - e1 * u2) * (1 / det);
        for (const std::uint32_t k : t) {
            along[k] = along[k] + s;
            up[k] = up[k] + r;
        }
    }
    for (std::size_t i = 0; i < model.vertices.size(); ++i) {
        Vertex& v = model.vertices[i];
        const Vec3 n = vec(v.normal);
        // Gram-Schmidt: the tangent at right angles to the normal.
        Vec3 t = along[i] - n * math::dot(n, along[i]);
        const bool usable = math::length(t) > 1e-12;
        t = usable ? math::normalized(t) : across(n);
        const double sign = usable && math::dot(math::cross(n, t), up[i]) < 0 ? -1 : 1;
        v.tangent = {static_cast<float>(t.x), static_cast<float>(t.y), static_cast<float>(t.z),
                     static_cast<float>(sign)};
    }
}

} // namespace prkos::model
