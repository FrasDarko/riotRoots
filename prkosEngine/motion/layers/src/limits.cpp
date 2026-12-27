#include "prkos/motion/layers/limits.hpp"

#include "limbs.hpp"
#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::layers {
namespace {
using math::Quat;
using math::Vec3;

/// A bone whose joint goes `beyondDeg` further than it does, or twice as far where that is less: a knee
/// stays a knee.
rig::Bone widened(const rig::Bone& bone, double beyondDeg, bool narrowToo) {
    rig::Bone out = bone;
    const auto further = [&](double endDeg) {
        return endDeg + std::copysign(narrowToo ? beyondDeg : std::min(beyondDeg, std::abs(endDeg)), endDeg);
    };
    const auto wider = [&](auto& range) {
        range.minDeg = further(range.minDeg);
        range.maxDeg = further(range.maxDeg);
    };
    wider(out.dof->a);
    wider(out.dof->b);
    wider(out.dof->t);
    return out;
}

/// The joint within its range and a little beyond.
Quat within(const rig::Bone& bone, const rig::Bone& range, Quat local, bool turnsFreely = false) {
    const rig::JointParams asIs = rig::quatToParams(bone, local);
    rig::JointParams in = rig::clampParams(range, asIs);
    if (turnsFreely) {
        in.z = asIs.z;
    }
    return in == asIs ? local : rig::paramsToQuat(bone, in);
}

Quat limitJoint(const biped::Body& body, const LimitRules& rules, double weight, NeutralPose& pose,
                biped::Bone bone, bool turnsFreely = false) {
    Quat& local = pose.local[std::size_t(bone)];
    const Quat before = local;
    const Quat in =
        within(body.bone(bone), widened(body.bone(bone), rules.beyondDeg, false), local, turnsFreely);
    local = weight < 1 ? math::slerp(local, in, weight) : in;
    return math::conjugate(local) * before;
}
} // namespace

Excess excessOf(const biped::Body& body, biped::Bone id, Quat local) {
    const rig::Bone& bone = body.bone(id);
    if (!bone.dof) {
        return {};
    }
    const rig::JointParams is = rig::quatToParams(bone, local), in = rig::clampParams(bone, is);
    return {std::hypot(is.x - in.x, is.y - in.y), std::abs(is.z - in.z)};
}

void limitLook(const biped::Body& body, const LimitRules& rules, double weight, NeutralPose& pose) {
    if (weight <= 0) {
        return;
    }
    // (she looks where she looked, as far as the head goes)
    Quat& head = pose.local[biped::Head];
    const Quat left = limitJoint(body, rules, weight, pose, biped::Neck);
    head = math::normalized(left * head);
    limitJoint(body, rules, weight, pose, biped::Head);
}

void limitLimbs(const biped::Body& body, const LimitRules& rules, double weight, NeutralPose& pose) {
    if (weight <= 0) {
        return;
    }
    limitLook(body, rules, weight, pose);
    const auto limit = [&](biped::Bone bone, bool turnsFreely = false) {
        limitJoint(body, rules, weight, pose, bone, turnsFreely);
    };
    limit(biped::UpperarmR, true);
    limit(biped::UpperarmL, true);
    for (const biped::Bone bone : {biped::ClavicleL, biped::ForearmL, biped::HandL}) {
        limit(bone);
    }
    for (const biped::Side side : biped::sides) {
        for (const biped::Bone bone : {biped::ThighR, biped::ShankR, biped::FootR, biped::ToesR}) {
            limit(biped::sided(bone, side));
        }
    }
}

void limitTrunk(const biped::Body& body, const LimitRules& rules, double weight, NeutralPose& pose) {
    if (weight <= 0) {
        return;
    }
    constexpr std::array spine{biped::Spine1, biped::Spine2, biped::Spine3};
    const auto chestCm = [&] { // (its lower end, from the pelvis' joint)
        const Quat hips = pose.local[biped::Pelvis];
        const Quat first = hips * pose.local[biped::Spine1], second = first * pose.local[biped::Spine2];
        return math::rotate(first, body.bone(biped::Spine1).to) +
               math::rotate(second, body.bone(biped::Spine2).to);
    };
    const Vec3 before = chestCm();
    const rig::Rotations asked = pose.local;
    // Each joint as far as it goes, the last one takes what is left. @return How far that is over its range.
    const auto shared = [&](double beyondDeg) {
        Quat left;
        double over = 0;
        for (const biped::Bone id : spine) {
            const rig::Bone &bone = body.bone(id), range = widened(bone, beyondDeg, true);
            const Quat all = math::normalized(left * asked[std::size_t(id)]);
            const Quat in = within(bone, range, all);
            left = math::conjugate(in) * all;
            over = math::length(math::logMap(math::normalized(left)));
            pose.local[std::size_t(id)] = id == spine.back() ? all : in;
        }
        return over;
    };
    constexpr double enough = 1e-6;
    if (shared(rules.beyondDeg) > enough) { // (more than all three have: as much over for each)
        double low = rules.beyondDeg, high = 90;
        for (int i = 0; i < 12; ++i) {
            const double middle = (low + high) / 2;
            (shared(middle) > enough ? low : high) = middle;
        }
        shared(high);
    }
    for (const biped::Bone id : spine) {
        Quat& local = pose.local[std::size_t(id)];
        local = weight < 1 ? math::slerp(asked[std::size_t(id)], local, weight) : local;
    }
    pose.pelvisCm = pose.pelvisCm + before - chestCm();
}

Late holdBack(const biped::Body& body, const NeutralPose& last, const Placement& lastAt, const Placement& at,
              double mostCm, const Late& still, NeutralPose& pose) {
    using Chain = std::array<int, 4>; // (from the trunk on; -1 for none)
    static constexpr std::array<Chain, 4> chains{
        {{biped::Neck, biped::Head, -1, -1},
         {biped::ClavicleL, biped::UpperarmL, biped::ForearmL, biped::HandL},
         {biped::ThighR, biped::ShankR, biped::FootR, biped::ToesR},
         {biped::ThighL, biped::ShankL, biped::FootL, biped::ToesL}}};
    const Quat from = frameOf(lastAt), to = frameOf(at), back = math::normalized(math::conjugate(to) * from);
    const detail::Turned was(body, last.local);
    detail::Turned is(body, pose.local);
    const auto wasAt = jointsCm(body, last), wantedAt = jointsCm(body, pose);
    Late late{};
    for (std::size_t which = 0; which < chains.size(); ++which) {
        const Chain& chain = chains[which];
        const auto each = [&](auto&& act) {
            for (std::size_t i = 0; i < chain.size() && chain[i] >= 0; ++i) {
                act(i, chain[i]);
            }
        };
        const int first = chain[0];
        Vec3 root = wantedAt[std::size_t(first)];
        root = root - math::rotate(is[first], body.bone(static_cast<biped::Bone>(first)).to);
        std::array<Quat, 4> wanted, turns;
        each([&](std::size_t i, int bone) { wanted[i] = is[bone]; });
        // The chain a share of the way from how it was turned to how it is to be. @return The longest way
        // from where it was, cm; `left`: to where it is to be.
        double left = 0;
        const auto wayAt = [&](double share) {
            Vec3 joint = root;
            double way = 0;
            left = 0;
            each([&](std::size_t i, int bone) {
                turns[i] = share < 1 ? math::slerp(back * was[bone], wanted[i], share) : wanted[i];
                joint = joint + math::rotate(turns[i], body.bone(static_cast<biped::Bone>(bone)).to);
                const Vec3 now = math::rotate(to, joint - pose.centreCm);
                const Vec3 before = math::rotate(from, wasAt[std::size_t(bone)] - last.centreCm);
                way = std::max(way, math::length(now - before));
                left = std::max(left, math::length(joint - wantedAt[std::size_t(bone)]));
            });
            return way;
        };
        if (still[which] <= 0 && wayAt(1) <= mostCm) {
            continue;
        }
        double low = 0, high = 1;
        for (int i = 0; i < 12; ++i) {
            const double middle = (low + high) / 2;
            (wayAt(middle) <= mostCm && left >= still[which] ? low : high) = middle;
        }
        wayAt(low);
        late[which] = left;
        each([&](std::size_t i, int bone) { is.set(bone, turns[i]); });
    }
    pose.local = is.local;
    return late;
}
} // namespace prkos::layers
