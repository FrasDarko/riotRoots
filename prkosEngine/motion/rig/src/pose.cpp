#include "prkos/motion/rig/pose.hpp"

#include <numbers>

namespace prkos::rig {
namespace {
using math::Quat;
using math::Vec3;
constexpr double d2r = std::numbers::pi / 180;
} // namespace

Quat worldRotation(const Pose& pose) {
    // Model (y up) to world (y down, z away from the viewer): x -> x, y -> -y, z -> -z.
    Quat r = math::rotX(std::numbers::pi);
    if (pose.wspin != 0) {
        r = r * math::rotZ(pose.wspin);
    }
    r = r * math::rotY(pose.yawDeg * d2r);
    if (pose.tilt != 0) {
        r = r * math::rotX(pose.tilt);
    }
    if (pose.spin != 0) {
        r = r * math::rotZ(pose.spin);
    }
    return r;
}

Rotations localRotations(const Skeleton& skeleton, const Pose& pose, bool limits) {
    Rotations locals{};
    for (const Bone& b : skeleton.bones()) {
        const auto i = static_cast<std::size_t>(b.index);
        Quat q = pose.hasRotation(b.index) ? pose.rotations[i] : paramsToQuat(b, pose.joints[i]);
        if (limits && b.dof && !b.free) {
            q = clampQuat(b, q);
        }
        locals[i] = q;
    }
    return locals;
}

Solved solve(const Skeleton& skeleton, const Rotations& locals, const Pose& pose) {
    Solved out;
    const double s = skeleton.unitsPerCm();
    out.unitsPerCm = s;
    out.yawDeg = pose.yawDeg;
    out.worldRotation = worldRotation(pose);

    for (const Bone& b : skeleton.bones()) {
        const auto i = static_cast<std::size_t>(b.index);
        BoneState& o = out.bones[i];
        o.local = locals[i];
        if (b.parent < 0) {
            o.rotation = out.worldRotation * locals[i];
            o.start = pose.root;
        } else {
            const BoneState& parent = out.bones[static_cast<std::size_t>(b.parent)];
            o.rotation = parent.rotation * locals[i];
            o.start = math::madd(parent.start, math::rotate(parent.rotation, b.at), s);
        }
        o.end = math::madd(o.start, math::rotate(o.rotation, b.to), s);
    }

    const std::vector<Point>& points = skeleton.points();
    for (std::size_t i = 0; i < points.size(); ++i) {
        out.points[i] = out.at(points[i].bone, points[i].offset);
    }

    const std::vector<Attachment>& attachments = skeleton.attachments();
    for (std::size_t i = 0; i < attachments.size(); ++i) {
        const AttachmentSpec& a = attachments[i].spec;
        const BoneState& hand = out.bones[static_cast<std::size_t>(attachments[i].bone)];
        AttachmentState& o = out.attachments[i];
        o.grip = out.at(attachments[i].bone, a.grip);
        o.direction =
            math::normalized(math::rotate(hand.rotation, pose.attachmentDirection[i].value_or(a.direction)));
        o.start = math::madd(o.grip, o.direction, -a.gripAtCm * s);
        o.end = math::madd(o.start, o.direction, a.lengthCm * s);
    }

    double mass = 0;
    Vec3 moment;
    for (const Bone& b : skeleton.bones()) {
        if (b.mass != 0) {
            mass += b.mass;
            moment = math::madd(moment, out.at(b.index, b.com), b.mass);
        }
    }
    out.bodyMass = mass;
    out.bodyCentreOfMass = moment * (1 / mass);
    for (std::size_t i = 0; i < attachments.size(); ++i) {
        const AttachmentSpec& a = attachments[i].spec;
        mass += a.massKg;
        moment = math::madd(moment,
                            math::madd(out.attachments[i].start, out.attachments[i].direction, a.comCm * s),
                            a.massKg);
    }
    out.mass = mass;
    out.centreOfMass = moment * (1 / mass);
    return out;
}

Solved solve(const Skeleton& skeleton, const Pose& pose, bool limits) {
    return solve(skeleton, localRotations(skeleton, pose, limits), pose);
}

} // namespace prkos::rig
