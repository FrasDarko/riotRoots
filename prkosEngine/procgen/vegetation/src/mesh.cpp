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
    bool reduced;
    double arc = 0, phase = -1;
    int group = 0;
    double start = 0, end = 1;
    Vertex vertex(Vec2 offset, Rgb rgb, double u = 0, double v = 0, Vec2 slope = {}) const {
        return {float(arc),
                float(section(form, arc)),
                float(offset.x),
                float(offset.y),
                float(start),
                float(end),
                float(phase),
                float(group),
                rgb,
                {float(slope.x), float(slope.y), float(std::sqrt(1 - math::dot(slope, slope)))},
                {float(u), float(v)}};
    }
    void quad(Vertex a, Vertex b, Vertex c, Vertex d) {
        mesh.insert(mesh.end(), {a, b, c, c, d, a});
    }
    void stem(Rgb green) {
        std::array<Vertex, 3> last{};
        const int steps = reduced ? 2 : 6;
        // Share one cross-section at each joint so the outside of a bend never cracks.
        for (int i = 0; i < 4; ++i) {
            for (int j = i ? 1 : 0; j <= steps; ++j) {
                arc = std::lerp(form.arc[i], form.arc[i + 1], double(j) / steps);
                auto delta = form.axis[i + 1] - form.axis[i];
                if (j == steps && i < 3) {
                    delta = form.axis[i + 2] - form.axis[i];
                }
                const Vec2 normal = Vec2{delta.y, -delta.x} * (1 / lengthOf(delta));
                const double t = arc / form.arc.back();
                const auto edge = normal * (form.radius * (1 - .52 * t));
                auto shade = tint(green, .68 + .32 * smooth(t * 3));
                std::array<Vertex, 3> next{
                    vertex(edge * (-1), tint(shade, reduced ? .76 : .48), 0, t, normal * -.72),
                    vertex(edge * .28, tint(shade, 1.18), .64, t),
                    vertex(edge, tint(shade, reduced ? 1.06 : .72), 1, t, normal * .72)};
                if (i || j) {
                    if (reduced) {
                        quad(last[0], last[2], next[2], next[0]);
                    } else {
                        for (int k = 0; k < 2; ++k) {
                            quad(last[k], last[k + 1], next[k + 1], next[k]);
                        }
                    }
                }
                last = next;
            }
        }
    }
    // Both resolutions sample the same outline. The distant one omits the fold between the edges.
    void blade(Vec2 reach, Rgb pigment, double width, double curl, bool petal) {
        const Vec2 side{-reach.y, reach.x};
        const Vec2 normal = side * (1 / lengthOf(side));
        const int steps = reduced ? 4 : 10;
        const int columns = reduced ? 2 : 4;
        std::array<Vertex, 4> last{};
        const auto base = vertex({}, tint(pigment, .42), .5, 0);
        const auto tip = vertex(reach, tint(pigment, 1.21), .5, 1);
        for (int j = 1; j < steps; ++j) {
            double t = double(j) / steps;
            // More samples around a petal's rounded end. Leaves taper to a sharp point.
            if (petal) {
                t = 1 - (1 - t) * (1 - t);
            }
            const double bulge = 4 * t * (1 - t);
            const double bow = curl * bulge;
            const double w =
                petal ? width * std::sqrt(bulge) * (.39 + .86 * t) : width * bulge * (.75 + .5 * t);
            const Vec2 centre = reach * t + side * bow;
            const double light = petal ? .38 + .79 * smooth((t - .12) / .77) : .59 + .56 * smooth(t);
            std::array<Vertex, 4> next;
            next[0] =
                vertex(centre - side * w, tint(pigment, light * (reduced ? .85 : .76)), 0, t, normal * -.61);
            next[columns - 1] = vertex(centre + side * w, tint(pigment, light * 1.04), 1, t, normal * .56);
            if (!reduced) {
                next[1] =
                    vertex(centre - side * (.045 * w), tint(pigment, light * .83), .48, t, normal * -.28);
                next[2] =
                    vertex(centre + side * (.045 * w), tint(pigment, light * 1.23), .52, t, normal * .24);
            }
            for (int k = 0; k < columns - 1; ++k) {
                if (j == 1) {
                    mesh.insert(mesh.end(), {base, next[k + 1], next[k]});
                } else {
                    quad(last[k], last[k + 1], next[k + 1], next[k]);
                }
                if (j == steps - 1) {
                    mesh.insert(mesh.end(), {next[k], next[k + 1], tip});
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
Mesh flowerMesh(const Species& s, const Form& f, bool reduced) {
    Brush b{{}, f, reduced};
    const auto key = genotype(s);
    b.stem(s.leaf);
    for (const auto& leaf : f.branches) {
        b.group = leaf.node;
        b.phase = leaf.phase;
        b.arc = leaf.arc;
        b.start = b.arc / f.arc.back();
        b.end = std::min(1., b.start + .13);
        const double light = .86 + .28 * (localSeed(key, {u"pigment", leaf.node}) / double(UINT32_MAX));
        const double arch = localSeed(key, {u"arch", leaf.node}) / double(UINT32_MAX);
        // The widest part is below .163 of the length. Leave room for the arch inside the .22 capsule.
        b.blade(leaf.reach, tint(s.leaf, light), .16, (leaf.node % 2 ? -1 : 1) * (.012 + .043 * arch), false);
    }
    b.group = 33;
    b.arc = f.arc.back();
    const double r = f.flowerRadius;
    for (int j = 0; j < s.petals; ++j) {
        auto noise = [&](int channel) { return localSeed(key, {u"petal", j, channel}) / double(UINT32_MAX); };
        b.start = .8 + .05 * noise(0);
        b.end = .97 + .03 * noise(1);
        // Let the breeze travel around the head. Neighbouring petals move together with a small lag.
        b.phase = 360 * degree * (j + .35 * noise(5)) / s.petals;
        auto reach = turn({0, r * (.83 + .15 * noise(2))}, (j + .13 * noise(3)) * 360 * degree / s.petals);
        b.blade(reach, tint(s.petal, .9 + .2 * noise(4)), std::min(.34, 2.4 / s.petals),
                .015 + .045 * noise(6), true);
    }
    b.phase = -1;
    b.start = .8;
    b.end = .92;
    if (reduced) {
        b.disc({}, r * .31, {1, .84f, .32f}, {.87f, .38f, .07f}, 8);
    } else {
        b.disc({}, r * .31, {1, .63f, .1f}, {.36f, .11f, .06f}, 24);
        for (int i = 0; i < 38; ++i) {
            double distance = std::sqrt(i / 38.);
            auto centre = turn({0, r * .27 * distance}, i * 137.5 * degree);
            b.disc(centre, r * (.046 - .017 * distance), {1, .94f, .55f},
                   tint({1, .61f, .09f}, 1.16 - .42 * distance), 5);
        }
    }
    return std::move(b.mesh);
}
} // namespace
Mesh bake(const Species& s, const Form& f) {
    return flowerMesh(s, f, false);
}
Mesh bakeReduced(const Species& s, const Form& f) {
    return flowerMesh(s, f, true);
}
Library makeLibrary(std::span<const Species> species) {
    Library library;
    for (const auto& s : species) {
        auto selection = resolve(s, {});
        if (auto* f = selection.best()) {
            double reach = f->arc.back() + std::max({s.flowerRadius, s.leafLength * 1.5, s.radius});
            library.flowers.push_back({s, *f, bake(s, *f), bakeReduced(s, *f), reach});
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
