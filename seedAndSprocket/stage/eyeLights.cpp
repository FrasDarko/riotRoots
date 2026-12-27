#include "stage/eyeLights.hpp"

namespace seedAndSprocket::stage {
namespace {
// Two small sources share the former beam's reach and total power.
constexpr float eyeReachM = 16, eyeStrength = 19, eyeApertureRad = .8f;
constexpr std::array<float, 3> eyeColour{1, .93f, .8f};
constexpr double intoDepth = .35;

} // namespace

// Read the fitted eye surfaces once on upload, including after a mask edit.
// A skin with painted eyes uses the biped's anatomical landmarks.
EyeOffsets eyeOffsets(const prkos::model::Model& model, const prkos::biped::Body& body) {
    auto eyes = body.spec().eyes;
    std::array<prkos::math::Vec3, 2> sums{};
    std::array<int, 2> counts{};
    const int head = model.findJoint("head");
    if (head < 0) {
        return eyes;
    }
    const auto pivot = model.joints[std::size_t(head)].bind.t;
    for (const auto& part : model.parts) {
        if (part.material < 0 || model.materials[std::size_t(part.material)].name != "eye") {
            continue;
        }
        for (std::size_t k = part.firstIndex; k < part.firstIndex + part.indexCount; ++k) {
            const auto& p = model.vertices[model.indices[k]].position;
            const auto local = prkos::math::Vec3{p[0], p[1], p[2]} - pivot;
            const auto i = local.x < 0 ? 0u : 1u;
            sums[i] = sums[i] + prkos::math::Vec3{local.z, local.y, -local.x};
            ++counts[i];
        }
    }
    for (std::size_t i = 0; i < eyes.size(); ++i) {
        if (counts[i]) {
            eyes[i] = sums[i] * (100. / counts[i]);
        }
    }
    return eyes;
}

std::array<prkos::paint::Lamp, 2> eyeLights(const EyeOffsets& eyes, const prkos::biped::Solved& pose,
                                            prkos::WorldPoint originM, double passDepthM, double rise,
                                            int carrier) {
    // Use the rendered orientation, even while the body and head face different ways.
    // Lamp direction Z points towards the viewer. Keep a little light on the walls behind.
    const auto forward = prkos::math::rotate(pose.bones[prkos::biped::Head].rotation, {1, 0, 0});
    const auto beam =
        prkos::math::normalized(prkos::math::Vec3{forward.x, forward.y, -forward.z - intoDepth});
    std::array<prkos::paint::Lamp, 2> lights;
    for (std::size_t i = 0; i < eyes.size(); ++i) {
        const auto eye = pose.at(prkos::biped::Head, eyes[i]) * (.01 / pose.unitsPerCm);
        const double depthM = eye.z + passDepthM;
        lights[i] = {.position = {originM.x + eye.x, originM.y + eye.y - rise * depthM},
                     .depthM = depthM,
                     .reachM = eyeReachM,
                     .strength = eyeStrength,
                     .colour = eyeColour,
                     .carrier = carrier,
                     .id = i + 1,
                     .apertureRad = eyeApertureRad,
                     .direction = {float(beam.x), float(beam.y), float(beam.z)},
                     .fogShare = 0,
                     .seen = false};
    }
    return lights;
}
} // namespace seedAndSprocket::stage
