#include "prkos/motion/layers/neutralPose.hpp"

#include "prkos/math/quaternion.hpp"

#include <algorithm>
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

math::Vec3 intoNeutral(const biped::Body& body, math::Vec3 centreCm, const Placement& at, math::Vec3 world) {
    const math::Vec3 up = math::rotate(math::rotX(-std::numbers::pi), world - point(at.box));
    const math::Vec3 fromCentre = up * (1 / body.unitsPerCm()) - centreCm;
    return math::rotate(math::rotY(-at.yawDeg * d2r),
                        math::rotate(math::rotZ(at.spinRad), fromCentre) + centreCm);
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
    out.centreCm = {0, out.pelvisCm.y + centreAbovePelvisCm, 0};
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
    const math::Vec3 c = pose.centreCm;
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
    if (pose.batArmStretch != 1) {
        const auto apart = [&](biped::Bone bone, math::Vec3 by) {
            rig::BoneState& state = out.bones[bone];
            state.start = state.start + by;
            const math::Vec3 longer = (state.end - state.start + by) * (pose.batArmStretch - 1);
            state.end = state.end + by + longer;
            return by + longer;
        };
        const math::Vec3 by = apart(biped::ForearmR, apart(biped::UpperarmR, {}));
        out.bones[biped::HandR].start = out.bones[biped::HandR].start + by;
        out.bones[biped::HandR].end = out.bones[biped::HandR].end + by;
        for (std::size_t i = 0; i < things.size(); ++i) {
            if (things[i].bone == biped::HandR) {
                rig::AttachmentState& thing = out.attachments[i];
                thing.start = thing.start + by;
                thing.end = thing.end + by;
                thing.grip = thing.grip + by;
            }
        }
    }
    return out;
}

std::array<math::Vec3, biped::boneCount> jointsCm(const biped::Body& body, const NeutralPose& pose) {
    const biped::Solved solved = placed(body, pose, {});
    std::array<math::Vec3, biped::boneCount> out;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const math::Vec3 at = solved.bones[i].end * (1 / body.unitsPerCm());
        out[i] = {at.x, -at.y, -at.z};
    }
    return out;
}

double farthestCm(const std::array<math::Vec3, biped::boneCount>& from,
                  const std::array<math::Vec3, biped::boneCount>& to) {
    double most = 0;
    for (std::size_t i = 0; i < from.size(); ++i) {
        most = std::max(most, math::length(from[i] - to[i]));
    }
    return most;
}

NeutralPose between(const NeutralPose& from, const NeutralPose& to, double share) {
    NeutralPose out = to;
    for (std::size_t i = 0; i < std::size_t(biped::boneCount); ++i) {
        out.local[i] = math::slerp(from.local[i], to.local[i], share);
    }
    for (std::size_t i = 0; i < out.held.size(); ++i) {
        out.held[i] = math::normalized(math::lerp(from.held[i], to.held[i], share));
    }
    out.pelvisCm = math::lerp(from.pelvisCm, to.pelvisCm, share);
    out.centreCm = math::lerp(from.centreCm, to.centreCm, share);
    out.batArmStretch += (from.batArmStretch - to.batArmStretch) * (1 - share);
    return out;
}

NeutralPose facing(NeutralPose pose, double fromDeg, double toDeg) {
    const math::Quat turn = math::rotY((fromDeg - toDeg) * d2r);
    pose.local[biped::Pelvis] = turn * pose.local[biped::Pelvis];
    pose.pelvisCm = math::rotate(turn, pose.pelvisCm);
    return pose;
}

math::Vec3 centreOfMassCm(const biped::Body& body, const NeutralPose& pose) {
    NeutralPose atRoot = pose;
    atRoot.pelvisCm = {};
    const math::Vec3 mass = placed(body, atRoot, {}).centreOfMass * (1 / body.unitsPerCm());
    return {mass.x, -mass.y, -mass.z};
}

double standingCentreCm(const biped::Body& body) {
    biped::Pose stand;
    stand.joints = biped::namedPose("stand");
    return -biped::solve(body, biped::grounded(body, stand, 0, 0)).centreOfMass.y / body.unitsPerCm();
}
} // namespace prkos::layers
