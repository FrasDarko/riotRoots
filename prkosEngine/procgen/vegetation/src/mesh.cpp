#include "internal.hpp"
#include "prkos/core/localSeed.hpp"
#include "prkos/procgen/vegetation/field.hpp"
#include <stdexcept>

namespace prkos::vegetation {
namespace {
Rgb tint(Rgb base, double brightness) {
    for (auto& c : base) {
        c = float(unit(c * brightness));
    }
    return base;
}
struct Brush {
    Mesh mesh;
    const Form& form;
    double arc = 0, phase = -1;
    int group = 0;
    double start = 0, end = 1;
    Vertex vertex(Vec2 offset, Rgb rgb, double u = 0, double v = 0, double ridge = 0) const {
        return {float(arc),
                float(section(form, arc)),
                float(offset.x),
                float(offset.y),
                float(start),
                float(end),
                float(phase),
                float(group),
                rgb,
                {float(ridge), 0, float(std::sqrt(1 - ridge * ridge))},
                {float(u), float(v)}};
    }
    void quad(Vertex a, Vertex b, Vertex c, Vertex d) {
        mesh.insert(mesh.end(), {a, b, c, c, d, a});
    }
    void stem(Rgb green) {
        std::array<Vertex, 3> last{};
        for (int i = 0; i < 4; ++i) {
            const auto delta = form.axis[i + 1] - form.axis[i];
            const Vec2 normal = Vec2{delta.y, -delta.x} * (1 / lengthOf(delta));
            for (int j = 0; j <= 6; ++j) {
                arc = std::lerp(form.arc[i], form.arc[i + 1], j / 6.);
                const double t = arc / form.arc.back();
                const auto edge = normal * (form.radius * (1 - .52 * t));
                std::array<Vertex, 3> next{vertex(edge * (-1), tint(green, .58), 0, t, -.7),
                                           vertex(edge * .38, tint(green, 1.22), .65, t),
                                           vertex(edge, tint(green, .72), 1, t, .7)};
                if (i || j) {
                    for (int k = 0; k < 2; ++k) {
                        quad(last[k], last[k + 1], next[k + 1], next[k]);
                    }
                }
                last = next;
            }
        }
    }
    // A folded blade. The crease is a shared vein between the shaded and lit halves.
    void blade(Vec2 reach, Rgb pigment, double width, double curl, bool petal) {
        Vec2 side{-reach.y, reach.x};
        std::array<Vertex, 4> last{};
        for (int j = 0; j <= 10; ++j) {
            double t = j * .1;
            const double bulge = 4 * t * (1 - t);
            double w = width * (petal ? std::sqrt(bulge) * (.40 + .86 * t) : bulge * (1.3 - .6 * t));
            Vec2 centre = reach * t + side * (curl * bulge);
            double light = (petal ? .56 : .70) + .51 * t;
            std::array<Vertex, 4> next{
                vertex(centre - side * w, tint(pigment, light * .68), 0, t, -.68),
                vertex(centre, tint(pigment, light), .49, t),
                vertex(centre + side * (w * .055), tint(pigment, light * 1.26), .54, t),
                vertex(centre + side * w, tint(pigment, light * .96), 1, t, .42)};
            if (j) {
                for (int k = 0; k < 3; ++k) {
                    quad(last[k], last[k + 1], next[k + 1], next[k]);
                }
            }
            last = next;
        }
    }
    void disc(Vec2 centre, double radius, Rgb inside, Rgb outside, int count) {
        const auto middle = vertex(centre, inside);
        for (int j = 0; j < count; ++j) {
            auto edge = [&](int i) {
                return vertex(centre + turn({radius, 0}, 360 * degree * i / count), outside);
            };
            mesh.insert(mesh.end(), {middle, edge(j), edge(j + 1)});
        }
    }
};
} // namespace
Mesh bake(const Species& s, const Form& f) {
    Brush b{{}, f};
    const auto key = genotype(s);
    b.stem(s.leaf);
    for (const auto& leaf : f.branches) {
        b.group = leaf.node;
        b.phase = leaf.phase;
        b.arc = leaf.arc;
        b.start = b.arc / f.arc.back();
        b.end = std::min(1., b.start + .13);
        const double light = .86 + .28 * (localSeed(key, {u"pigment", leaf.node}) / double(UINT32_MAX));
        b.blade(leaf.reach, tint(s.leaf, light), .16, leaf.node % 2 ? -.06 : .06, false);
    }
    b.group = 33;
    b.phase = -1;
    b.arc = f.arc.back();
    const double r = f.flowerRadius;
    for (int j = 0; j < s.petals; ++j) {
        auto noise = [&](int channel) { return localSeed(key, {u"petal", j, channel}) / double(UINT32_MAX); };
        b.start = .8 + .05 * noise(0);
        b.end = .97 + .03 * noise(1);
        auto reach = turn({0, r * (.83 + .15 * noise(2))}, (j + .13 * noise(3)) * 360 * degree / s.petals);
        b.blade(reach, tint(s.petal, .9 + .2 * noise(4)), std::min(.34, 2.4 / s.petals), .035, true);
    }
    b.start = .8;
    b.end = .92;
    b.disc({}, r * .31, {1, .63f, .1f}, {.4f, .12f, .09f}, 24);
    for (int i = 0; i < 31; ++i) {
        auto centre = turn({0, r * .26 * std::sqrt(i / 31.)}, i * 137.5 * degree);
        b.disc(centre, r * .039, {1, 1, .75f}, {1, .67f, .18f}, 6);
    }
    return std::move(b.mesh);
}
// Sockets and growth times survive simplification. Each leaf and petal keeps its centre fold.
static Mesh simplify(const Species& s, const Form& f) {
    Brush b{{}, f};
    for (int i = 0; i < 4; ++i) {
        Vec2 edge{f.radius, 0};
        b.arc = f.arc[i];
        auto a = b.vertex(edge * (-1), s.leaf), c = b.vertex(edge, s.leaf);
        b.arc = f.arc[i + 1];
        b.quad(a, c, b.vertex(edge, s.leaf), b.vertex(edge * (-1), s.leaf));
    }
    for (const auto& leaf : f.branches) {
        b.group = leaf.node;
        b.phase = leaf.phase;
        b.arc = leaf.arc;
        b.start = b.arc / f.arc.back();
        b.end = std::min(1., b.start + .13);
        auto mid = leaf.reach * .5;
        Vec2 side{-mid.y * .32, mid.x * .32};
        b.quad(b.vertex({}, s.leaf), b.vertex(mid + side, tint(s.leaf, .7)),
               b.vertex(leaf.reach, tint(s.leaf, 1.14), 0, 1), b.vertex(mid - side, s.leaf));
    }
    b.group = 33;
    b.phase = -1;
    b.arc = f.arc.back();
    b.start = .8;
    b.end = .99;
    b.disc({}, f.flowerRadius * .86, s.petal, tint(s.petal, 1.12), 10);
    b.disc({}, f.flowerRadius * .33, {1, .8f, .2f}, {1, .6f, .2f}, 6);
    return std::move(b.mesh);
}
Library makeLibrary(std::span<const Species> species) {
    Library library;
    for (const auto& s : species) {
        auto selection = resolve(s, {});
        if (auto* f = selection.best()) {
            double reach = f->arc.back() + std::max({s.flowerRadius, s.leafLength * 1.5, s.radius});
            library.flowers.push_back({s, *f, bake(s, *f), simplify(s, *f), reach});
        } else {
            throw std::runtime_error("No open-ground form for " + s.id);
        }
    }
    return library;
}
double limitedAngle(double raw, double left, double right) {
    const double limit = raw < 0 ? left : right;
    if (limit <= .00001) {
        return 0;
    }
    const double t = std::abs(raw) / limit;
    return t <= .8 ? raw : std::copysign(limit * (1 - .04 / (t - .6)), raw);
}
Pose animate(const Form& f, Frame frame) {
    frame.wind = std::clamp(frame.wind, -1., 1.);
    const double t = frame.seconds;
    const double gust = std::max(0., std::sin(t * 2.2));
    double wind = frame.wind * (.35 * std::sin(t * .7) + .15 * std::sin(t * 1.3) +
                                .65 * gust * gust * gust * gust + .12 * std::sin(t * 2.7));
    const double angle = limitedAngle(wind * std::max(f.left, f.right) + frame.contact, f.left, f.right);
    Pose pose;
    const auto axis = bent(f, angle);
    for (int i = 0; i < 4; ++i) {
        auto d = axis[i + 1] - axis[i];
        double a = angle * fraction(i);
        pose.joints[i] = {float(axis[i].x), float(axis[i].y), float(d.x), float(d.y)};
        pose.spans[i] = {float(f.arc[i]), float(f.arc[i + 1] - f.arc[i]), float(std::cos(a)),
                         float(std::sin(a))};
    }
    pose.clock = {float(smooth(frame.growth / .8) * f.arc.back()), float(unit(frame.growth)), float(t),
                  float(flutter * std::abs(frame.wind))};
    return pose;
}
Vec2 deform(const Vertex& v, const Pose& p) {
    const auto [tip, growth, t, amplitude] = p.clock;
    // Unreached sections must collapse onto the moving tip, even before their own segment starts.
    int index = int(v.segment);
    while (index > 0 && tip < p.spans[index][0]) {
        --index;
    }
    const auto& j = p.joints[index];
    const auto& span = p.spans[index];
    const double u = unit((std::min(v.arc, tip) - span[0]) / span[1]);
    Vec2 pivot{j[0] + u * j[2], j[1] + u * j[3]};
    const double length = p.spans[3][0] + p.spans[3][1];
    double k = v.group == 0 ? smooth((tip - v.arc) / (.03 * length))
                            : smooth(((v.group == 33 ? growth : tip / length) - v.start) / (v.end - v.start));
    auto o = turn({v.x * k, v.y * k}, v.phase < 0 ? 0 : amplitude * std::sin(t * 5 + v.phase) * v.uv[1]);
    if (v.arc == 0) {
        return pivot + o;
    }
    return pivot + Vec2{o.x * span[2] + o.y * span[3], o.y * span[2] - o.x * span[3]};
}
} // namespace prkos::vegetation
