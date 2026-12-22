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
            threads.append(capsule(start, end, .016, .011, 5, joint));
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
            rays.append(capsule({0, 0, .24 + .66 * radius}, {d.x * .87, d.y * .87, .24 + .37 * radius},
                                .055 * radius, .045 * radius, 6, joint));
        }
        b.add(rays, stigma);
    }
    return b.finish();
}
} // namespace prkos::vegetation
