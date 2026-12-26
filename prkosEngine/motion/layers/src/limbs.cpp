#include "limbs.hpp"

#include "prkos/math/easing.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::layers::detail {
using biped::Side;
using math::Quat;
using math::Vec3;
constexpr double pi = std::numbers::pi, d2r = pi / 180;

Turned::Turned(const biped::Body& body, const rig::Rotations& pose) : local(pose), body_(&body) {
    for (const rig::Bone& bone : body.skeleton().bones()) {
        setLocal(bone.index, pose[std::size_t(bone.index)]);
    }
}

void Turned::set(int bone, Quat world) {
    const int parent = body_->skeleton().bone(bone).parent;
    world_[std::size_t(bone)] = world;
    local[std::size_t(bone)] = parent < 0 ? world : math::conjugate(world_[std::size_t(parent)]) * world;
}

void Turned::setLocal(int bone, Quat own) {
    const int parent = body_->skeleton().bone(bone).parent;
    local[std::size_t(bone)] = own;
    world_[std::size_t(bone)] = parent < 0 ? own : world_[std::size_t(parent)] * own;
}

Quat boneAlong(Vec3 way, Vec3 hinge) {
    const Vec3 y = way * -1;
    const Vec3 x = math::normalized(math::cross(y, hinge));
    return math::fromBasis(x, y, math::cross(x, y));
}

Quat clavicleFor(const biped::Body& body, Side side, Quat chest, Vec3 arm) {
    const biped::Bone clavicle = biped::sided(biped::ClavicleR, side);
    if (!body.spec().rhythm) {
        return {};
    }
    const biped::ShoulderRhythm& rhythm = *body.spec().rhythm;
    const Vec3 own = math::rotate(math::conjugate(chest), arm);
    const double raised = std::acos(std::clamp(-own.y, -1., 1.)) / d2r;
    const double share = std::clamp((raised - rhythm.startDeg) / (rhythm.endDeg - rhythm.startDeg), 0., 1.);
    return rig::paramsToQuat(body.bone(clavicle),
                             {rhythm.elevationDeg * share, -rhythm.retractionDeg * share, 0});
}

Vec3 along(double deg, double spreadDeg, Side side) {
    const double c = std::cos(spreadDeg * d2r), z = std::sin(spreadDeg * d2r);
    return {std::cos(deg * d2r) * c, std::sin(deg * d2r) * c, side == Side::Right ? z : -z};
}

void armAlong(Turned& out, Side side, Vec3 upper, Vec3 lower) {
    const biped::Body& body = out.body();
    out.setLocal(biped::sided(biped::ClavicleR, side), clavicleFor(body, side, out[biped::Spine3], upper));
    // The hinge stands across both bones, the forearm bent forward about it. With the arm straight it is
    // where it hangs.
    const Vec3 across = math::cross(upper, lower);
    const Vec3 hinge = math::length(across) > .08 ? math::normalized(across) : Vec3{0, 0, 1};
    out.set(biped::sided(biped::UpperarmR, side), boneAlong(upper, hinge));
    out.set(biped::sided(biped::ForearmR, side), boneAlong(lower, hinge));
    if (side == Side::Left) {
        out.setLocal(biped::HandL, rig::paramsToQuat(body.bone(biped::HandL), {-16, -5, 0}));
    }
}

Vec3 hold(Turned& out, Vec3 bat) {
    const rig::AttachmentSpec& held = *out.body().held(Side::Right);
    const Quat elbow = out[biped::ForearmR];
    const Vec3 own = math::rotate(math::conjugate(elbow), bat);
    // Along the forearm the bat says nothing of the forearm's own turn. The turn is counted from a quarter
    // back to three quarters on, so that the bat on either side of a straight arm is no jump.
    const double aside = std::hypot(own.x, own.z);
    double turn = std::atan2(-own.z, own.x);
    if (turn < -pi / 2) {
        turn += 2 * pi;
    }
    constexpr double tells = .45;
    out.set(biped::ForearmR, elbow * math::rotY(turn * math::smoothstep(aside / tells)));
    const Vec3 turned = math::rotate(math::conjugate(out[biped::ForearmR]), bat);
    const double wanted = std::atan2(turned.y, turned.x) - std::atan2(held.direction.y, held.direction.x);
    out.setLocal(biped::HandR, math::rotZ(std::clamp(wanted, -30 * d2r, 20 * d2r)));
    return math::rotate(math::conjugate(out[biped::HandR]), bat);
}
} // namespace prkos::layers::detail
