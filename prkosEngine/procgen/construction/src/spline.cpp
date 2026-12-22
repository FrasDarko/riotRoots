#include "profile.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace prkos::construction {
Vec3 Hermite::point(double t) const {
    return ((a * t + b) * t + c) * t + d;
}
Vec3 Hermite::derivative(double t) const {
    return (a * (3 * t) + b * 2) * t + c;
}
std::vector<Hermite> hermite(std::span<const AxisPoint> axis) {
    if (axis.empty()) {
        return {{{}, {}, {0, 1, 0}, {}}};
    }
    if (axis.size() < 2) {
        throw std::invalid_argument("Spline needs two endpoints");
    }
    auto slope = [&](size_t i) {
        size_t lo = i == 0 ? 0 : i - 1, hi = std::min(i + 1, axis.size() - 1);
        return axis[i].tangent.value_or((axis[hi].point - axis[lo].point) * (1. / double(hi - lo)));
    };
    std::vector<Hermite> result;
    for (size_t i = 1; i < axis.size(); ++i) {
        auto u = slope(i - 1), v = slope(i), d = axis[i].point - axis[i - 1].point;
        result.push_back({u + v - d * 2, d * 3 - u * 2 - v, u, axis[i - 1].point});
    }
    return result;
}
Vec3 transport(Vec3 side, Vec3 from, Vec3 to) {
    double denom = 1 + dot(from, to);
    if (denom > 1e-8) {
        side = side - (from + to) * (dot(side, to) / denom);
    }
    return normalized(side - to * dot(side, to));
}
int splineDetail(double pixels) {
    return pixels <= 200 ? 16 : pixels <= 400 ? 32 : pixels <= 800 ? 48 : pixels <= 1600 ? 64 : 80;
}
void validateSpline(const SplineSurface& s) {
    auto valid = [](Vec3 v) { return std::abs(v.x) <= 4 && std::abs(v.y) <= 4 && std::abs(v.z) <= 4; };
    if (s.axis.size() > 16 || s.axis.size() == 1 || s.sections.size() > 24) {
        throw std::invalid_argument("Invalid spline size");
    }
    for (auto& a : s.axis) {
        if (!valid(a.point) || (a.tangent && !valid(*a.tangent))) {
            throw std::invalid_argument("Invalid spline axis");
        }
    }
    double prev = -1;
    for (auto& k : s.sections) {
        if (!(k.at >= 0 && k.at <= 1 && k.at - prev >= .001 && k.profile >= Profile::Flat &&
              k.profile <= Profile::Convex && k.left >= .01 && k.left <= 4 && k.right >= .01 &&
              k.right <= 4 && std::abs(k.curve) <= 3 && std::abs(k.fold) <= 3 && std::abs(k.twist) <= 360 &&
              std::abs(k.lift) <= 3 && std::abs(k.curl) <= 3 && k.thickness >= 0 && k.thickness <= 1)) {
            throw std::invalid_argument("Invalid spline section");
        }
        prev = k.at;
    }
}
namespace {
constexpr double pi = std::numbers::pi;
using Channels = std::array<double, 8>;
Channels channels(const Section& s) {
    return {s.left,
            s.right,
            s.curve + (s.profile == Profile::Concave  ? .5
                       : s.profile == Profile::Convex ? -.5
                                                      : 0),
            s.fold + (s.profile == Profile::VFold ? .55 : 0),
            s.twist,
            s.lift,
            s.curl,
            s.thickness};
}
// One interval lookup for all channels. Harmonic slopes preserve local extrema.
struct CrossSections {
    struct Key {
        double at;
        Channels value, m{};
    };
    std::vector<Key> keys;
    explicit CrossSections(const SplineSurface& s) {
        for (auto& k : s.sections) {
            keys.push_back({k.at, channels(k)});
        }
        if (keys.empty()) {
            keys.push_back({0, channels({})});
        }
        for (size_t i = 1; i + 1 < keys.size(); ++i) {
            auto& a = keys[i - 1];
            auto& b = keys[i];
            auto& c = keys[i + 1];
            for (size_t j = 0; j < b.value.size(); ++j) {
                double u = (b.value[j] - a.value[j]) / (b.at - a.at),
                       v = (c.value[j] - b.value[j]) / (c.at - b.at);
                if (u * v > 0) {
                    b.m[j] = 2 * u * v / (u + v);
                }
            }
        }
    }
    Channels sample(double t) const {
        auto it = std::ranges::upper_bound(keys, t, {}, &Key::at);
        if (it == keys.begin()) {
            return it->value;
        }
        if (it == keys.end()) {
            return keys.back().value;
        }
        auto& a = *(it - 1);
        auto& b = *it;
        double h = b.at - a.at, x = (t - a.at) / h;
        auto result = a.value;
        for (size_t i = 0; i < result.size(); ++i) {
            double d = b.value[i] - a.value[i], u = h * a.m[i], v = h * b.m[i];
            result[i] += x * (u + x * (3 * d - 2 * u - v + x * (u + v - 2 * d)));
        }
        return result;
    }
};
struct Frame {
    Vec3 centre, along, side;
};
struct Row {
    Frame frame;
    Vec3 normal;
    Channels section;
    double t, radius;
};
struct Surface {
    const Recipe& r;
    std::vector<Hermite> axis;
    CrossSections sections;
    std::array<Frame, 65> guide{};
    bool fine, closed = false;
    bool has(Modifier op) const {
        return std::ranges::find(r.order, op) != r.order.end();
    }
    Frame frame(double t) const {
        double a = t * double(axis.size());
        auto i = std::min(size_t(a), axis.size() - 1);
        auto p = axis[i].point(a - double(i)) * r.length;
        auto d = axis[i].derivative(a - double(i)) * (r.length * double(axis.size()));
        if (has(Modifier::Bend)) {
            p.x += r.bend * t * t;
            d.x += 2 * r.bend * t;
        }
        return {p, length(d) > 1e-10 ? normalized(d) : Vec3{0, 1, 0}, {}};
    }
    Surface(const Recipe& recipe, double pixels)
        : r(recipe), axis(hermite(r.spline.axis)), sections(r.spline), fine(pixels > 200) {
        Frame prev{{}, {0, 1, 0}, {1, 0, 0}};
        for (size_t i = 0; i < guide.size(); ++i) {
            auto f = frame(double(i) / 64);
            f.side = transport(prev.side, prev.along, f.along);
            guide[i] = prev = f;
        }
        for (auto& k : r.spline.sections) {
            closed |= fine && k.thickness * r.radius * pixels / r.length >= 1.5;
        }
    }
    Row row(double s) const {
        double t = .5 - .5 * std::cos(pi * s);
        auto f = frame(t);
        auto& g = guide[size_t(t * 64)];
        auto side = transport(g.side, g.along, f.along);
        auto c = sections.sample(t);
        double a = (c[4] + (has(Modifier::Twist) ? r.twist * t : 0)) * pi / 180;
        f.side = side * std::cos(a) + cross(side, f.along) * std::sin(a);
        return {f, cross(f.side, f.along), c, t, width(r, t) * std::sqrt(4 * t * (1 - t))};
    }
    Vec3 point(const Row& row, double x, double face = 1) const {
        auto& [f, n, c, t, radius] = row;
        double u = std::abs(x), q = x * x;
        double fold = r.anatomy.type == Venation::None ? 0 : r.anatomy.fold * std::sin(pi * t);
        Vec3 p{x * radius * c[x < 0 ? 0 : 1], 0,
               radius * (c[5] + c[2] * q + c[3] * u + c[6] * q * q * q + fold * q)};
        for (auto op : r.order) {
            if (op == Modifier::Ruffle) {
                ruffle(p, r, t, fine);
            }
            if (op == Modifier::Lobes) {
                p.x *= lobeWidth(r.lobes, t, x > 0, fine);
            }
        }
        if (closed) {
            p.z += face * .5 * r.radius * std::sqrt(4 * t * (1 - t)) * std::max(.0001, c[7]);
        }
        return f.centre + f.side * p.x + n * p.z;
    }
};
// Split worst intervals first. Bound both the midpoint chord error and local change of slope.
template <class Error> void refine(std::vector<double>& cuts, int cap, Error error) {
    std::ranges::sort(cuts);
    cuts.erase(std::unique(cuts.begin(), cuts.end(), [](double a, double b) { return b - a < 1e-6; }),
               cuts.end());
    std::vector<double> errors;
    for (size_t i = 1; i < cuts.size(); ++i) {
        errors.push_back(error(cuts[i - 1], cuts[i]));
    }
    while (int(errors.size()) < cap) {
        auto it = std::ranges::max_element(errors);
        if (*it <= 1) {
            break;
        }
        auto i = it - errors.begin();
        double a = cuts[i], b = cuts[i + 1], m = .5 * (a + b);
        *it = error(a, m);
        errors.insert(it + 1, error(m, b));
        cuts.insert(cuts.begin() + i + 1, m);
    }
}
} // namespace

Sweep splineSurface(const Recipe& r, double pixels, double error) {
    validateSpline(r.spline);
    if (!(pixels > 0 && error > 0 && r.length > 0 && r.radius > 0)) {
        throw std::invalid_argument("Invalid spline scale");
    }
    Surface surface(r, pixels);
    std::vector<double> rows{0, .25, .5, .75, 1}, cols{-1, 0, 1};
    auto seed = [&](double t) { rows.push_back(std::acos(1 - 2 * t) / pi); };
    for (auto& k : r.spline.sections) {
        seed(k.at);
    }
    for (size_t i = 1; i < surface.axis.size(); ++i) {
        seed(double(i) / double(surface.axis.size()));
    }
    if (surface.has(Modifier::Lobes) && r.lobes.depth > 0) {
        int repeats = r.lobes.count * (surface.fine ? 4 : 2);
        for (int i = 1; i < repeats; ++i) {
            seed(.07 + .86 * i / repeats);
        }
    }
    double scale = pixels / (r.length * error);
    auto score = [&](Vec3 a, Vec3 m, Vec3 b) {
        auto d = m - (a + b) * .5;
        double chord = scale * std::sqrt(d.x * d.x + d.y * d.y + .5 * d.z * d.z);
        double change = 1 - dot(normalized(m - a), normalized(b - m));
        return std::max(chord, std::min(change * 30, scale * length(b - a) * .1));
    };
    refine(rows, surface.fine ? 128 : 36, [&](double a, double b) {
        auto l = surface.row(a), m = surface.row(.5 * (a + b)), h = surface.row(b);
        double worst = 0;
        for (double x : {-1., -.5, 0., .5, 1.}) {
            worst = std::max(worst, score(surface.point(l, x), surface.point(m, x), surface.point(h, x)));
        }
        return worst;
    });
    std::vector<Row> grid;
    for (double s : rows) {
        grid.push_back(surface.row(s));
    }
    refine(cols, surface.fine ? 32 : 8, [&](double a, double b) {
        double worst = 0;
        for (size_t i = 1; i + 1 < grid.size(); i += std::max(size_t(1), grid.size() / 12)) {
            auto& l = grid[i];
            worst = std::max(worst,
                             score(surface.point(l, a), surface.point(l, .5 * (a + b)), surface.point(l, b)));
        }
        return worst;
    });
    Sweep result;
    result.closed = surface.closed;
    auto& mesh = result.mesh;
    using Index = std::uint32_t;
    auto add = [&](const Row& row, double x, double sign) {
        result.uv.push_back({.5 + .5 * x, row.t});
        return mesh.point(surface.point(row, x, sign), rigid(0));
    };
    auto base = add(grid.front(), 0, 1), tip = add(grid.back(), 0, 1);
    auto strip = [&](Index a, Index b, Index c, Index d) {
        if (a != b) {
            mesh.triangle(a, b, c);
        }
        if (c != d) {
            mesh.triangle(a, c, d);
        }
    };
    std::vector<Index> prev(cols.size(), base), back(prev), front(prev), bottom(prev);
    for (size_t i = 1; i < grid.size(); ++i) {
        for (size_t j = 0; j < cols.size(); ++j) {
            front[j] = i + 1 == grid.size() ? tip : add(grid[i], cols[j], 1);
            if (result.closed) {
                bottom[j] = i + 1 == grid.size() ? tip : add(grid[i], cols[j], -1);
            }
            if (j > 0) {
                strip(prev[j - 1], prev[j], front[j], front[j - 1]);
                if (result.closed) {
                    strip(back[j], back[j - 1], bottom[j - 1], bottom[j]);
                }
            }
        }
        if (result.closed) {
            strip(back.front(), prev.front(), front.front(), bottom.front());
            strip(prev.back(), back.back(), bottom.back(), front.back());
            back.swap(bottom);
        }
        prev.swap(front);
    }
    return result;
}
} // namespace prkos::construction