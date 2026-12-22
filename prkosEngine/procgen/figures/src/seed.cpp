#include "prkos/procgen/figures/seed.hpp"

#include "prkos/procgen/construction/mesh.hpp"

#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace prkos::figures {
using namespace construction;

model::Model seedModel(double lengthCm, const SeedLook& look) {
    if (!(lengthCm > 0)) {
        throw std::invalid_argument("seedModel: the length must be positive");
    }
    ModelBuilder b("seed pod (generated)");
    b.joint("root", -1, {});
    const int husk = b.material("husk", look.husk, look.roughness, 0);
    const int stem = b.material("stem", look.stem, look.roughness, 0);

    const double half = lengthCm / 200; // metres: the husk's semi-axis along its length
    const double width = 0.66 * half;   // the prototype's ratio of the husk's two radii
    // The husk: a surface of revolution about X, its radius an ellipse's along the length.
    constexpr int bands = 8;
    std::vector<Vec2> profile;
    for (int i = 0; i <= bands; ++i) {
        const double th = std::numbers::pi * i / bands;
        profile.push_back(
            {half - 2 * half * (1 - std::cos(th)) / 2, i == 0 || i == bands ? 0 : width * std::sin(th)});
    }
    b.add(revolve({}, {1, 0, 0}, {0, 1, 0}, profile, 14, rigid(0)), husk, 60);

    // The stem leaves the husk's end and curves up: two rods, as the prototype's quadratic curve.
    const std::array<Vec3, 3> along{Vec3{0.92 * half, 0, 0}, Vec3{1.18 * half, 0.04 * half, 0},
                                    Vec3{1.32 * half, 0.22 * half, 0}};
    b.add(capsule(along[0], along[1], 0.11 * half, 0.09 * half, 8, rigid(0)), stem, 60);
    b.add(capsule(along[1], along[2], 0.09 * half, 0.07 * half, 8, rigid(0)), stem, 60);
    return b.finish();
}

} // namespace prkos::figures
