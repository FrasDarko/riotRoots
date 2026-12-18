#include "prkos/motion/rig/skeleton.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace prkos::rig {
namespace {
using math::Quat;
using math::Vec3;
constexpr double d2r = std::numbers::pi / 180;

std::size_t axisIndex(Axis axis) {
    return static_cast<std::size_t>(axis);
}

Vec3 mirrored(Vec3 v) {
    return {v.x, v.y, -v.z};
}

// The left side's degrees of freedom: rotations about x and y change sign, those about z do not.
Dof mirroredDof(const Dof& d, Axis boneAxis) {
    Dof m = d;
    m.a.sign = d.a.axis == Axis::Z ? d.a.sign : -d.a.sign;
    m.b.sign = d.b.axis == Axis::Z ? d.b.sign : -d.b.sign;
    m.t.sign = boneAxis == Axis::Z ? d.t.sign : -d.t.sign;
    return m;
}
} // namespace

Skeleton::Skeleton(const SkeletonSpec& spec) : spec_(spec), unitsPerCm_(spec.unitsPerCm) {
    // Every bone with its side and its parent's id: the midline and the right side as listed, then the
    // left side as their mirror image.
    struct Entry {
        Bone bone;
        std::string parentId;
    };
    const auto sided = [&](const std::string& name) {
        return std::any_of(spec.bones.begin(), spec.bones.end(),
                           [&](const BoneSpec& b) { return b.name == name && b.side != Side::None; });
    };
    std::vector<Entry> list;
    const auto entry = [&](const BoneSpec& b, Side side) {
        const char* suffix = side == Side::Right ? "_R" : side == Side::Left ? "_L" : "";
        Entry e;
        e.bone.id = b.name + suffix;
        e.bone.name = b.name;
        e.bone.side = side;
        e.bone.at = side == Side::Left ? mirrored(b.at) : b.at;
        e.bone.to = side == Side::Left ? mirrored(b.to) : b.to;
        e.bone.com = side == Side::Left ? mirrored(b.com) : b.com;
        e.bone.axis = b.axis;
        e.bone.unitAxis[axisIndex(b.axis)] = 1;
        e.bone.mass = b.mass;
        e.bone.free = b.free;
        e.bone.dof = b.dof && side == Side::Left ? std::optional<Dof>(mirroredDof(*b.dof, b.axis)) : b.dof;
        e.parentId = b.parent.empty() ? std::string() : sided(b.parent) ? b.parent + suffix : b.parent;
        return e;
    };
    for (const BoneSpec& b : spec.bones) {
        list.push_back(entry(b, b.side == Side::None ? Side::None : Side::Right));
    }
    for (const BoneSpec& b : spec.bones) {
        if (b.side != Side::None) {
            list.push_back(entry(b, Side::Left));
        }
    }

    // Order: parents first, otherwise as listed.
    std::vector<bool> placed(list.size(), false);
    const auto add = [&](auto&& self, std::size_t i) -> void {
        if (placed[i]) {
            return;
        }
        placed[i] = true;
        int parent = -1;
        if (!list[i].parentId.empty()) {
            const auto it = std::find_if(list.begin(), list.end(),
                                         [&](const Entry& e) { return e.bone.id == list[i].parentId; });
            if (it == list.end()) {
                throw std::runtime_error("skeleton: bone '" + list[i].bone.id + "' names a missing parent '" +
                                         list[i].parentId + "'");
            }
            self(self, static_cast<std::size_t>(it - list.begin()));
            parent = find(list[i].parentId);
        }
        Bone bone = list[i].bone;
        bone.index = static_cast<int>(bones_.size());
        bone.parent = parent;
        bones_.push_back(std::move(bone));
    };
    for (std::size_t i = 0; i < list.size(); ++i) {
        add(add, i);
    }
    if (boneCount() > maxBones) {
        throw std::runtime_error("skeleton: more than " + std::to_string(maxBones) + " bones");
    }

    // Points: once on a midline bone, once per side on a sided one. All of the right side come first.
    for (const Side side : {Side::Right, Side::Left}) {
        const char* suffix = side == Side::Right ? "_R" : "_L";
        for (const PointSpec& p : spec.points) {
            const int midline = find(p.bone);
            const std::string id = midline >= 0 ? p.name : p.name + suffix;
            const int bone = midline >= 0 ? midline : find(p.bone + suffix);
            if (bone < 0) {
                throw std::runtime_error("skeleton: point '" + p.name + "' names a missing bone '" + p.bone +
                                         "'");
            }
            if (findPoint(id) >= 0) {
                continue;
            }
            points_.push_back({id, bone, midline < 0 && side == Side::Left ? mirrored(p.offset) : p.offset});
        }
    }
    if (points_.size() > static_cast<std::size_t>(maxPoints)) {
        throw std::runtime_error("skeleton: more than " + std::to_string(maxPoints) + " points");
    }

    for (const AttachmentSpec& a : spec.attachments) {
        attachments_.push_back({a, require(a.bone)});
    }
    if (attachments_.size() > static_cast<std::size_t>(maxAttachments)) {
        throw std::runtime_error("skeleton: more than " + std::to_string(maxAttachments) + " attachments");
    }
}

int Skeleton::find(std::string_view id) const {
    for (const Bone& b : bones_) {
        if (b.id == id) {
            return b.index;
        }
    }
    return -1;
}

int Skeleton::require(std::string_view id) const {
    const int index = find(id);
    if (index < 0) {
        throw std::runtime_error("skeleton: no bone '" + std::string(id) + "'");
    }
    return index;
}

int Skeleton::findPoint(std::string_view id) const {
    for (std::size_t i = 0; i < points_.size(); ++i) {
        if (points_[i].id == id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Skeleton::findAttachment(std::string_view name) const {
    for (std::size_t i = 0; i < attachments_.size(); ++i) {
        if (attachments_[i].spec.name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Skeleton::attachmentOn(int bone) const {
    for (std::size_t i = 0; i < attachments_.size(); ++i) {
        if (attachments_[i].bone == bone) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

Quat paramsToQuat(const Bone& bone, JointParams p) {
    if (!bone.dof) {
        return {};
    }
    const Dof& d = *bone.dof;
    Vec3 v;
    v[axisIndex(d.a.axis)] += d.a.sign * p[0] * d2r;
    v[axisIndex(d.b.axis)] += d.b.sign * p[1] * d2r;
    return math::expMap(v) * math::axisAngle(bone.unitAxis, d.t.sign * p[2] * d2r);
}

JointParams quatToParams(const Bone& bone, Quat q) {
    if (!bone.dof) {
        return {};
    }
    const Dof& d = *bone.dof;
    const math::SwingTwist parts = math::swingTwist(q, bone.unitAxis);
    const Vec3 v = math::logMap(parts.swing);
    const double t = math::twistAngle(parts.twist, bone.unitAxis);
    return {d.a.sign * v[axisIndex(d.a.axis)] / d2r, d.b.sign * v[axisIndex(d.b.axis)] / d2r,
            d.t.sign * t / d2r};
}

JointParams clampParams(const Bone& bone, JointParams p) {
    if (!bone.dof) {
        return {};
    }
    const Dof& d = *bone.dof;
    double a = p[0];
    double b = p[1];
    const double t = std::max(d.t.minDeg, std::min(d.t.maxDeg, p[2]));
    // The swing's ellipse has one semi-axis per side of each component.
    const double semiA = a > 0 ? d.a.maxDeg : -d.a.minDeg;
    const double semiB = b > 0 ? d.b.maxDeg : -d.b.minDeg;
    if (semiA <= 0) {
        a = 0;
    }
    if (semiB <= 0) {
        b = 0;
    }
    const double e =
        (semiA > 0 ? (a / semiA) * (a / semiA) : 0) + (semiB > 0 ? (b / semiB) * (b / semiB) : 0);
    if (e > 1) {
        const double k = 1 / std::sqrt(e);
        a *= k;
        b *= k;
    }
    return {a, b, t};
}

Quat clampQuat(const Bone& bone, Quat q) {
    return paramsToQuat(bone, clampParams(bone, quatToParams(bone, q)));
}

} // namespace prkos::rig
