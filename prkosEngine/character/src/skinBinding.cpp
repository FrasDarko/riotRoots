#include "prkos/character/skinBinding.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::character {
namespace {
using math::Quat;
using math::Vec3;

// glTF model axes in the rig's world at yaw 0: the model faces +Z, the rig +x; up is +Y and -y; the
// model's left is +X, which is away from the viewer, +z.
constexpr Vec3 worldOfModelX{0, 0, 1};
constexpr Vec3 worldOfModelY{0, -1, 0};
constexpr Vec3 worldOfModelZ{1, 0, 0};
Vec3 worldOfModel(Vec3 v) {
    return worldOfModelX * v.x + worldOfModelY * v.y + worldOfModelZ * v.z;
}

// The shortest rotation taking unit vector `from` to unit vector `to`.
Quat shortestArc(Vec3 from, Vec3 to) {
    const double d = math::dot(from, to);
    if (d > 1 - 1e-12) {
        return {};
    }
    if (d < -1 + 1e-12) {
        const Vec3 other = std::abs(from.x) < 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        return math::axisAngle(math::normalized(math::cross(from, other)), std::acos(-1.0));
    }
    const Vec3 axis = math::cross(from, to);
    return math::normalized(Quat{axis.x, axis.y, axis.z, 1 + d});
}
} // namespace

SkinBinding::SkinBinding(const model::Model& model, const rig::Skeleton& skeleton,
                         const rig::Solved& bindPose, const BindingOptions& options) {
    const std::size_t jointCount = model.joints.size();
    links_.resize(jointCount);
    jointOfBone_.assign(static_cast<std::size_t>(skeleton.boneCount()), -1);

    // Which joint each bone drives.
    for (const rig::Bone& bone : skeleton.bones()) {
        const auto renamed = options.jointOfBone.find(bone.id);
        const int joint = model.findJoint(renamed != options.jointOfBone.end() ? renamed->second : bone.id);
        if (joint < 0) {
            unmatched_.push_back(bone.id);
            continue;
        }
        jointOfBone_[static_cast<std::size_t>(bone.index)] = joint;
        links_[static_cast<std::size_t>(joint)].bone = bone.index;
    }

    // Parents first, so a joint that follows another is placed after it.
    std::vector<bool> placed(jointCount, false);
    const auto visit = [&](auto&& self, std::size_t j) -> void {
        if (placed[j]) {
            return;
        }
        placed[j] = true;
        const int parent = model.joints[j].parent;
        if (parent >= 0) {
            self(self, static_cast<std::size_t>(parent));
        }
        order_.push_back(static_cast<int>(j));
    };
    for (std::size_t j = 0; j < jointCount; ++j) {
        visit(visit, j);
    }

    for (const int j : order_) {
        Link& link = links_[static_cast<std::size_t>(j)];
        link.parent = model.joints[static_cast<std::size_t>(j)].parent;
        link.bindM = model.joints[static_cast<std::size_t>(j)].bind.t;
        link.carrier = link.bone >= 0     ? link.bone
                       : link.parent >= 0 ? links_[static_cast<std::size_t>(link.parent)].carrier
                                          : 0;
        if (link.bone < 0) {
            continue;
        }
        const rig::BoneState& bone = bindPose.bones[static_cast<std::size_t>(link.bone)];

        // The fit: turn the model's bone onto the rig's. The model's bone runs to the joint of the rig
        // bone that starts where this one ends; a bone with no such joint keeps the fit of the one above.
        if (options.fitDirections) {
            bool found = false;
            for (const rig::Bone& child : skeleton.bones()) {
                const int childJoint = jointOfBone_[static_cast<std::size_t>(child.index)];
                if (child.parent != link.bone || childJoint < 0) {
                    continue;
                }
                const rig::BoneState& next = bindPose.bones[static_cast<std::size_t>(child.index)];
                const Vec3 rigTo = next.start - bone.start;
                const Vec3 modelTo =
                    worldOfModel(model.joints[static_cast<std::size_t>(childJoint)].bind.t - link.bindM);
                if (math::length(next.start - bone.end) > 1e-6 * (1 + math::length(rigTo)) ||
                    math::length(rigTo) < 1e-9 || math::length(modelTo) < 1e-9) {
                    continue; // a branch (a thigh off the pelvis), not the bone's own length
                }
                link.fit = shortestArc(math::normalized(modelTo), math::normalized(rigTo));
                found = true;
                break;
            }
            const int above = link.parent >= 0 ? links_[static_cast<std::size_t>(link.parent)].carrier : -1;
            if (!found && above >= 0 && jointOfBone_[static_cast<std::size_t>(above)] >= 0) {
                link.fit =
                    links_[static_cast<std::size_t>(jointOfBone_[static_cast<std::size_t>(above)])].fit;
            }
        }
        const Quat toBone = math::conjugate(bone.rotation) * link.fit;
        link.axisX = math::rotate(toBone, worldOfModelX);
        link.axisY = math::rotate(toBone, worldOfModelY);
        link.axisZ = math::rotate(toBone, worldOfModelZ);
    }

    // What joints under no other joint follow: the root bone's joint, or failing that any driven joint.
    anchor_ = jointOfBone_.empty() ? -1 : jointOfBone_[0];
    for (std::size_t i = 0; anchor_ < 0 && i < order_.size(); ++i) {
        if (links_[static_cast<std::size_t>(order_[i])].bone >= 0) {
            anchor_ = order_[i];
        }
    }
}

void SkinBinding::pose(const rig::Solved& solved, double unitsPerMetre, std::span<const Quat> extra,
                       SkinPose& out) const {
    struct Placed {
        Vec3 x, y, z; // where the model's axes point now
        Vec3 pivot;   // where the joint is now, metres from the origin
    };
    const double metres = 1 / unitsPerMetre;
    const Vec3 origin = solved.bones[0].start * metres;
    out.originM = origin;
    out.palette.resize(links_.size());
    std::vector<Placed> placed(links_.size());

    const auto driven = [&](const Link& link) {
        const rig::BoneState& bone = solved.bones[static_cast<std::size_t>(link.bone)];
        return Placed{math::rotate(bone.rotation, link.axisX), math::rotate(bone.rotation, link.axisY),
                      math::rotate(bone.rotation, link.axisZ), bone.start * metres - origin};
    };
    // Carried rigidly by joint `by`, already placed as `up`.
    const auto carried = [&](const Link& link, const Link& by, const Placed& up) {
        const Vec3 offset = link.bindM - by.bindM;
        Placed p = up;
        p.pivot = up.pivot + up.x * offset.x + up.y * offset.y + up.z * offset.z;
        return p;
    };

    for (const int j : order_) {
        const auto k = static_cast<std::size_t>(j);
        const Link& link = links_[k];
        Placed& p = placed[k];
        if (link.bone >= 0) {
            p = driven(link);
        } else if (link.parent >= 0) {
            p = carried(link, links_[static_cast<std::size_t>(link.parent)],
                        placed[static_cast<std::size_t>(link.parent)]);
        } else if (anchor_ >= 0) {
            const Link& anchor = links_[static_cast<std::size_t>(anchor_)];
            p = carried(link, anchor, driven(anchor));
        } else {
            // Nothing of the model is driven: it stands as modelled where the rig's root is.
            p = {worldOfModelX, worldOfModelY, worldOfModelZ, worldOfModel(link.bindM)};
        }
        if (link.bone < 0 && k < extra.size() && !(extra[k] == Quat{})) {
            const Quat carrier = solved.bones[static_cast<std::size_t>(link.carrier)].rotation;
            const Quat turn = carrier * extra[k] * math::conjugate(carrier);
            p.x = math::rotate(turn, p.x);
            p.y = math::rotate(turn, p.y);
            p.z = math::rotate(turn, p.z);
        }
        const math::Affine world{p.x, p.y, p.z, p.pivot};
        out.palette[k] = model::toJointMatrix(world * math::Affine::translation(-link.bindM));
    }
}

} // namespace prkos::character
