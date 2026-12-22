#include "prkos/procgen/vegetation/assemblyModels.hpp"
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
} // namespace prkos::vegetation
