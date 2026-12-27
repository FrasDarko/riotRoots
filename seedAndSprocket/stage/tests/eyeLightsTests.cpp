// Compare the lights with the actual skinned eye vertices through yaw and pitch changes.
#include "stage/eyeLights.hpp"

#include "prkos/character/bipedSkin.hpp"
#include "prkos/character/skinModel.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) try {
    using namespace prkos;
    namespace stage = seedAndSprocket::stage;
    if (argc != 2) {
        throw std::runtime_error("expected a skin folder");
    }
    const biped::Body body(biped::defaultBodySpec());
    const auto skin = character::readSkinInfo(argv[1]);
    const auto model = std::make_shared<const model::Model>(character::skinModel(skin, {.body = &body}));
    const auto eyes = stage::eyeOffsets(*model, body);
    const character::BipedSkin bound(model, body);
    const auto part = std::ranges::find(model->parts, "eye", &model::Part::name);
    if (part == model->parts.end()) {
        throw std::runtime_error("missing eyes");
    }
    constexpr WorldPoint origin{14, -5};
    constexpr double rise = .43, pass = .75;
    double worst = 0;
    for (const int yaw : {0, -45, -85, -90, -110, -180, 0, -180}) {
        for (const int pitch : {-41, 0, 36}) {
            biped::Pose pose;
            pose.yawDeg = yaw;
            pose.joints[biped::Head] = {double(pitch), 0, 0};
            const auto solved = biped::solve(body, pose);
            character::SkinPose placed;
            bound.pose(body, solved, placed);
            const auto lights = stage::eyeLights(eyes, solved, origin, pass, rise, 3);
            std::array<math::Vec3, 2> sums{};
            std::array<int, 2> count{};
            for (std::size_t k = part->firstIndex; k < part->firstIndex + part->indexCount; ++k) {
                const auto index = model->indices[k];
                const auto eye = model->vertices[index].position[0] < 0 ? 0u : 1u;
                sums[eye] = sums[eye] + model::skinned(*model, placed.palette, index);
                ++count[eye];
            }
            const auto& head = placed.palette[bound.binding().jointOf(biped::Head)];
            for (std::size_t i = 0; i < 2; ++i) {
                const auto& lamp = lights[i];
                if (!count[i] || lamp.seen || lamp.carrier != 3 || lamp.strength <= 0 ||
                    lights[0].id == lights[1].id) {
                    throw std::runtime_error("expected two distinct eye lights without visible lenses");
                }
                const auto world = placed.originM + sums[i] * (1. / count[i]);
                const math::Vec3 shown{lamp.position.x - origin.x,
                                       lamp.position.y - origin.y + rise * lamp.depthM, lamp.depthM - pass};
                worst = std::max(worst, math::length(shown - world));
                // Model +Z projects along the gaze, including on an immediate reversal.
                const auto& d = lamp.direction;
                if (std::abs(d[0] * head[6] - d[1] * head[2]) > 1e-5 ||
                    d[0] * head[2] + d[1] * head[6] < -1e-6) {
                    throw std::runtime_error("light turns away from the face");
                }
            }
        }
    }
    std::cout << "Maximum light-to-eye error " << worst << " m\n";
    return worst < 1e-6 ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
