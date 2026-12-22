#include "prkos/procgen/vegetation/assemblyModels.hpp"
#include "internal.hpp"
#include <stdexcept>
namespace prkos::vegetation {
model::Model stemModel() {
    construction::ModelBuilder builder("Stem");
    std::vector<construction::Ring> rings;
    for (int i = 0; i <= 4; ++i) {
        double t = i * .25;
        auto joint = builder.joint("section" + std::to_string(i), i - 1, {0, t, 0});
        double radius = 1 - .52 * t;
        rings.push_back({construction::ellipse({0, t, 0}, {radius, 0, 0}, {0, 0, -radius}, 24),
                         construction::rigid(joint)});
    }
    builder.add(construction::loft(rings, 0, 0), builder.material("stem", 0xffffff, .48f, 0));
    return builder.finish();
}
model::Model roundModel(int n) {
    if (n < 6 || n > 80) {
        throw std::invalid_argument("Invalid sphere resolution");
    }
    construction::ModelBuilder b("Centre");
    b.joint("root", -1, {});
    b.add(construction::sphere({}, 1, {0, 1, 0}, n, n / 2, construction::rigid(0)),
          b.material("centre", 0xffffff, .46f, 0));
    return b.finish();
}
namespace {
// Five stations are enough for a filament at flower zoom.
construction::Patch filamentCurve(math::Vec3 start, math::Vec3 end, double root, double tip, double lift) {
    using namespace construction;
    auto d = end - start;
    const std::array<AxisPoint, 2> points{{{start, d + Vec3{0, 0, lift}}, {end, d - Vec3{0, 0, lift}}}};
    auto curve = hermite(points).front();
    std::array<Ring, 5> rings{};
    auto side = normalized(Vec3{d.y, -d.x, 0});
    for (int j = 0; j <= 4; ++j) {
        double t = j * .25, r = std::lerp(root, tip, t);
        auto up = normalized(cross(curve.derivative(t), side));
        rings[j] = {ellipse(curve.point(t), side * r, up * r, 6), rigid(0)};
    }
    return loft(rings, 0, tip, 1);
}
} // namespace
model::Model centreModel(const FlowerCentre& c, std::uint32_t seed, Rgb pigment, bool reduced) {
    using namespace construction;
    auto layout = stamenLayout(c, seed);
    ModelBuilder b("Flower centre");
    const auto joint = rigid(b.joint("root", -1, {}));
    auto colour = [](Rgb rgb, double gain) {
        std::uint32_t packed = 0;
        for (auto channel : rgb) {
            packed = (packed << 8) | std::uint32_t(unit(channel * gain) * 255 + .5);
        }
        return packed;
    };
    if (!reduced) {
        Recipe sepal;
        sepal.length = .93;
        sepal.radius = .22;
        sepal.bend = 0;
        sepal.twist = 0;
        sepal.widths = {1, 1.3, .14};
        sepal.spline.axis = {{{0, 0, -1.42}}, {{0, .55, -1.23}}, {{0, 1, -1.18}}};
        sepal.spline.sections = {{0, Profile::VFold}, {1, Profile::Concave}};
        auto blade = splineSurface(sepal, 64, 1).mesh;
        Patch cup;
        for (int k = 0; k < 5; ++k) {
            auto part = blade;
            for (auto& p : part.points) {
                auto xy = turn({p.x, p.y}, k * 72 * degree);
                p.x = xy.x;
                p.y = xy.y;
            }
            cup.append(part);
        }
        b.add(cup, b.material("calyx", 0x507537, .76f, 0));
    }
    const auto filament = b.material("filament", colour(pigment, 1.55), .66f, 0);
    const auto anther = b.material("anther", colour(pigment, 1), .52f, 0);
    const auto pistil = b.material("pistil", colour(c.colour, 1), .67f, 0);
    const auto stigma = b.material("stigma", colour(c.colour, .59), .58f, 0);
    if (reduced) {
        auto disc = sphere({}, .88, {0, 0, 1}, 16, 8, joint);
        for (auto& p : disc.points) {
            p.z *= .18;
        }
        b.add(disc, anther);
    } else {
        Patch threads, heads;
        for (const auto& [a, tip] : layout) {
            Vec3 start{a.x, a.y, .16}, end{tip.x, tip.y, .27};
            threads.append(filamentCurve(start, end, .017, .009, .38));
            const auto across = turn(tip, 90 * degree) * .046;
            Vec3 offset{across.x, across.y, .01};
            heads.append(capsule(end - offset, end + offset, .036, .031, 7, joint));
        }
        b.add(threads, filament);
        b.add(heads, anther);
    }
    const auto radius = c.pistil;
    auto bulb = sphere({0, 0, .24}, radius, {0, 0, 1}, reduced ? 14 : 32, reduced ? 7 : 16, joint);
    for (auto& p : bulb.points) {
        p.z = .24 + (p.z - .24) * .64;
    }
    b.add(bulb, pistil);
    if (!reduced) {
        Patch rays;
        for (int i = 0; i < 10; ++i) {
            auto d = turn({0, radius}, i * 36 * degree);
            rays.append(filamentCurve({0, 0, .24 + .66 * radius}, {d.x * .87, d.y * .87, .24 + .37 * radius},
                                      .06 * radius, .026 * radius, .32 * radius));
        }
        b.add(rays, stigma);
    }
    return b.finish();
}
} // namespace prkos::vegetation
