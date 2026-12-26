#include "prkos/motion/layers/neutralPose.hpp"

#include "prkos/math/quaternion.hpp"

#include <numbers>

namespace prkos::layers {
namespace {
constexpr double d2r = std::numbers::pi / 180;
math::Vec3 point(math::Vec2 p) {
    return {p.x, p.y, 0};
}
} // namespace

math::Quat frameOf(const Placement& at) {
    return math::rotX(std::numbers::pi) * math::rotZ(-at.spinRad) * math::rotY(at.yawDeg * d2r);
}

NeutralPose neutralOf(const biped::Body& body, const biped::Solved& solved, math::Vec2 box) {
    const math::Quat back = math::conjugate(frameOf({.box = box, .yawDeg = solved.yawDeg}));
    NeutralPose out;
    for (int i = 0; i < biped::boneCount; ++i) {
        out.local[std::size_t(i)] = solved.bones[std::size_t(i)].local;
    }
    const rig::BoneState& pelvis = solved.bones[biped::Pelvis];
    out.local[biped::Pelvis] = back * pelvis.rotation;
    out.pelvisCm = math::rotate(back, pelvis.start - point(box)) * (1 / body.unitsPerCm());
    const auto& things = body.skeleton().attachments();
    for (std::size_t i = 0; i < things.size(); ++i) {
        const math::Quat hand = solved.bones[std::size_t(things[i].bone)].rotation;
        out.held[i] = math::rotate(math::conjugate(hand), solved.attachments[i].direction);
    }
    out.curl = solved.curl;
    out.breath = solved.breath;
    out.hairBend = solved.hairBend;
    return out;
}

biped::Solved placed(const biped::Body& body, const NeutralPose& pose, const Placement& at) {
    const math::Quat upright = math::rotX(std::numbers::pi), spin = math::rotZ(-at.spinRad);
    const math::Quat yaw = math::rotY(at.yawDeg * d2r);
    const math::Vec3 c = pose.centreCm();
    rig::Pose how;
    how.wspin = -at.spinRad;
    how.yawDeg = at.yawDeg;
    how.root = math::madd(point(at.box),
                          math::rotate(upright, c + math::rotate(spin, math::rotate(yaw, pose.pelvisCm) - c)),
                          body.unitsPerCm());
    const auto& things = body.skeleton().attachments();
    for (std::size_t i = 0; i < things.size(); ++i) {
        how.attachmentDirection[i] = pose.held[i];
    }
    biped::Solved out;
    static_cast<rig::Solved&>(out) = rig::solve(body.skeleton(), pose.local, how);
    out.curl = pose.curl;
    for (const biped::Side side : biped::sides) {
        if (body.held(side) == nullptr) {
            const std::size_t i = biped::index(side);
            out.fingertip[i] =
                out.at(biped::sided(biped::HandR, side), biped::fingerTip(body.spec(), side, pose.curl[i]));
        }
    }
    out.breath = pose.breath;
    out.hairBend = pose.hairBend;
    return out;
}
} // namespace prkos::layers
