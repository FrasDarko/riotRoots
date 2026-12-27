#include "prkos/motion/biped/pose.hpp"

#include "prkos/math/quaternion.hpp"
#include "surface.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace prkos::biped {
namespace {
using math::Quat;
using math::Vec3;
using Joints = std::array<rig::JointParams, rig::maxBones>;
constexpr double d2r = std::numbers::pi / 180;

// Sets a joint on both sides, named by its right-side bone.
void both(Joints& j, Bone rightBone, rig::JointParams p) {
    j[rightBone] = p;
    j[sided(rightBone, Side::Left)] = p;
}

struct NamedPose {
    const char* name;
    Joints (*make)();
};

Joints zeroPose() {
    return {};
}
Joints standPose() {
    Joints j{};
    j[Spine1] = {2, 0, 0};
    j[Neck] = {-3, 0, 0};
    j[Head] = {3, 0, 0};
    both(j, UpperarmR, {4, 8, 0});
    both(j, ForearmR, {14, 0, 10});
    both(j, HandR, {0, -5, 0});
    both(j, ThighR, {3, 3, 0});
    both(j, ShankR, {6, 0, 0});
    both(j, FootR, {3, 0, 0});
    j[HandL] = {-16, -5, 0}; // the empty hand's wrist extended, as it rests with the arm hanging
    return j;
}
Joints tPose() {
    Joints j{};
    both(j, UpperarmR, {0, 90, 0});
    return j;
}
// Handedness check: the right arm (bat) raised forward, the left down.
Joints raiseRightPose() {
    Joints j{};
    j[UpperarmR] = {150, 10, 0};
    j[ForearmR] = {20, 0, 0};
    j[UpperarmL] = {5, 8, 0};
    j[ForearmL] = {20, 0, 0};
    both(j, ThighR, {3, 3, 0});
    both(j, ShankR, {6, 0, 0});
    both(j, FootR, {3, 0, 0});
    return j;
}
// A running contact, static.
Joints stridePose() {
    Joints j{};
    j[Spine1] = {8, 0, 0};
    j[Neck] = {-6, 0, 0};
    j[UpperarmR] = {-35, 10, 0};
    j[ForearmR] = {70, 0, 10};
    j[UpperarmL] = {45, 8, 0};
    j[ForearmL] = {85, 0, 10};
    j[ThighR] = {55, 0, 0};
    j[ShankR] = {60, 0, 0};
    j[FootR] = {5, 0, 0};
    j[ThighL] = {-15, 0, 0};
    j[ShankL] = {35, 0, 0};
    j[FootL] = {-25, 0, 0};
    j[ToesL] = {30, 0, 0};
    j[Spine2] = {0, 0, 8};
    return j;
}
// A tucked salto, static.
Joints tuckPose() {
    Joints j{};
    j[Spine1] = {40, 0, 0};
    j[Spine2] = {18, 0, 0};
    j[Spine3] = {6, 0, 0};
    j[Neck] = {20, 0, 0};
    both(j, ThighR, {125, 5, 0});
    both(j, ShankR, {135, 0, 0});
    both(j, FootR, {-20, 0, 0});
    both(j, UpperarmR, {60, 15, 0});
    both(j, ForearmR, {100, 0, 0});
    return j;
}

constexpr std::array<NamedPose, 6> namedPoses{{{"zero", zeroPose},
                                               {"stand", standPose},
                                               {"tpose", tPose},
                                               {"raiseRight", raiseRightPose},
                                               {"stride", stridePose},
                                               {"tuck", tuckPose}}};
} // namespace

Joints namedPose(std::string_view name) {
    for (const NamedPose& p : namedPoses) {
        if (name == p.name) {
            return p.make();
        }
    }
    throw std::runtime_error("biped: no pose named '" + std::string(name) + "'");
}

rig::Solved bindPose(const Body& body) {
    rig::Pose pose;
    both(pose.joints, UpperarmR, {0, 45, 0});
    return rig::solve(body.skeleton(), pose, false);
}

std::vector<std::string> poseNames() {
    std::vector<std::string> names;
    for (const NamedPose& p : namedPoses) {
        names.emplace_back(p.name);
    }
    return names;
}

Solved solve(const Body& body, const Pose& pose, const SolveOptions& options) {
    const rig::Skeleton& skeleton = body.skeleton();
    rig::Rotations locals = rig::localRotations(skeleton, pose, options.limits);

    // The clavicle follows the arm's elevation in the chest frame.
    if (options.rhythm && body.spec().rhythm) {
        const ShoulderRhythm& rh = *body.spec().rhythm;
        for (const Side s : sides) {
            const Bone clavicle = sided(ClavicleR, s);
            const Bone upperarm = sided(UpperarmR, s);
            const Vec3 dir = math::rotate(locals[clavicle] * locals[upperarm], {0, -1, 0});
            const double elevation = std::acos(std::max(-1.0, std::min(1.0, -dir.y))) / d2r;
            const double t =
                std::max(0.0, std::min(1.0, (elevation - rh.startDeg) / (rh.endDeg - rh.startDeg)));
            if (t > 0) {
                locals[clavicle] =
                    rig::paramsToQuat(body.bone(clavicle), {rh.elevationDeg * t, -rh.retractionDeg * t, 0}) *
                    locals[clavicle];
            }
        }
    }

    // The body turned toward the viewer: a yaw about the vertical scaled by cos(yaw), so it fades out as
    // she faces the viewer during a turn; the hips least, the chest and the head more.
    const double cy = std::cos(pose.yawDeg * d2r);
    if (options.cheat && cy != 0) {
        const Cheat& ch = *options.cheat;
        const auto pre = [&](Bone b, double deg) {
            if (deg != 0) {
                locals[b] = math::rotY(-deg * cy * d2r) * locals[b];
            }
        };
        pre(Pelvis, ch.pelvis);
        const double chest = (ch.chest - ch.pelvis) / 2;
        pre(Spine2, chest);
        pre(Spine3, chest);
        pre(Neck, ch.head - ch.chest);
    }

    Solved out;
    static_cast<rig::Solved&>(out) = rig::solve(skeleton, locals, pose);
    for (const Side s : sides) {
        if (body.held(s) != nullptr) {
            continue;
        }
        const double curl = pose.curl[index(s)].value_or(1);
        out.curl[index(s)] = curl;
        out.fingertip[index(s)] = out.at(sided(HandR, s), fingerTip(body.spec(), s, curl));
    }
    out.breath = pose.breath;
    out.hairBend = pose.hairBend;
    return out;
}

Pose grounded(const Body& body, const Pose& pose, double x, double y, const SolveOptions& options) {
    Pose p = pose;
    p.root = {};
    const Solved r = solve(body, p, options);
    double lowest = -std::numeric_limits<double>::infinity();
    for (const Side s : sides) {
        for (const Point k : {HeelR, BallR, TipR}) {
            lowest = std::max(lowest, r.points[sided(k, s)].y);
        }
    }
    p.root = {x, y - lowest, 0};
    return p;
}

double depthInGround(const Body& body, const Solved& solved, std::optional<GroundQuery> ground, double y,
                     bool arms) {
    const double deep = detail::groundPen(body, solved, ground, y, false, arms);
    return std::isfinite(deep) ? deep : detail::groundPen(body, solved, std::nullopt, y, false, arms);
}

} // namespace prkos::biped
