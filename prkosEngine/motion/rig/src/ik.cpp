#include "prkos/motion/rig/ik.hpp"

#include "prkos/math/twoBone.hpp"

#include <cmath>

namespace prkos::rig {
namespace {
using math::Quat;
using math::Vec3;
} // namespace

Quat orient(const Skeleton& skeleton, const Solved& solved, int bone, Quat world) {
    return math::conjugate(solved.parentRotation(skeleton, bone)) * world;
}

LimbRotations twoBone(const Skeleton& skeleton, const Solved& solved, int upper, int lower, Vec3 target,
                      Vec3 pole, double bendSign) {
    const double s = solved.unitsPerCm;
    const Bone& lo = skeleton.bone(lower);
    const BoneState& up = solved.bones[static_cast<std::size_t>(upper)];
    const double upperLength = math::length(lo.at) * s;
    const double lowerLength = math::length(lo.to) * s;
    const Vec3 root = up.start;

    math::TwoBoneLimits limits;
    limits.shortest = std::abs(upperLength - lowerLength) + 1e-4 * s;
    limits.longest = (upperLength + lowerLength) * (1 - 1e-6);
    limits.directionIfNone = math::rotate(up.rotation, {0, -1, 0});
    limits.poleIfNone = math::rotate(up.rotation, {1, 0, 0});
    const math::TwoBoneReach g = math::reachTwoBone(root, target, upperLength, lowerLength, pole, limits);

    // Bone frames: local -y along the bone, local x toward the bend side, z = x cross y; the lower bone
    // keeps the upper bone's z, which is the hinge axis.
    const Vec3 yUpper = math::normalized(root - g.middle);
    const Vec3 bend = g.pole * bendSign;
    const Vec3 xUpper = math::normalized(bend - yUpper * math::dot(bend, yUpper));
    const Vec3 zUpper = math::cross(xUpper, yUpper);
    const Vec3 yLower = math::normalized(g.middle - g.end);
    const Vec3 xLower = math::normalized(math::cross(yLower, zUpper));
    const Vec3 zLower = math::cross(xLower, yLower);
    const Quat upperWorld = math::fromBasis(xUpper, yUpper, zUpper);
    const Quat lowerWorld = math::fromBasis(xLower, yLower, zLower);

    LimbRotations out;
    out.upper = math::conjugate(solved.parentRotation(skeleton, upper)) * upperWorld;
    out.lower = math::conjugate(upperWorld) * lowerWorld;
    out.middle = g.middle;
    out.end = g.end;
    return out;
}

} // namespace prkos::rig
