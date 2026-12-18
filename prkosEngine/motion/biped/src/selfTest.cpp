#include "prkos/motion/biped/selfTest.hpp"

#include "prkos/math/quaternion.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/pose.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace prkos::biped {
namespace {
using math::Quat;
using math::Vec3;

std::string fixed(double v, int digits = 2) {
    char text[48];
    std::snprintf(text, sizeof text, "%.*f", digits, v);
    return text;
}
std::string scientific(double v) {
    char text[48];
    std::snprintf(text, sizeof text, "%.1e", v);
    return text;
}
double mirrorError(Vec3 right, Vec3 left) {
    return std::max({std::abs(right.x - left.x), std::abs(right.y - left.y), std::abs(right.z + left.z)});
}
} // namespace

std::vector<SelfTestResult> selfTestBody() {
    std::vector<SelfTestResult> res;
    const auto ok = [&](std::string name, bool pass, std::string info = {}) {
        res.push_back({std::move(name), pass, std::move(info)});
    };
    const Body body(defaultBodySpec());
    const double s = body.unitsPerCm();
    const SolveOptions plain{};

    // Stature: vertex to sole in the zero pose.
    const Solved z = solve(body, grounded(body, Pose{}, 0, 0), plain);
    const double stature = -z.bones[Head].end.y / s;
    ok("stature 175 cm (zero pose)", std::abs(stature - 175) < 0.6, fixed(stature, 1) + " cm");

    // Joint heights against the ANSUR II landmarks at 175 cm, and the foot length.
    struct Landmark {
        const char* name;
        double value;
        double expected;
    };
    const Landmark landmarks[] = {
        {"ankle", -z.bones[ShankR].end.y / s, 6.7},
        {"knee", -z.bones[ShankR].start.y / s, 48.1},
        {"hip", -z.bones[ThighR].start.y / s, 91.8},
        {"C7", -z.bones[Spine3].end.y / s, 150.7},
        {"shoulder (acromion - 3)", -z.bones[ClavicleR].end.y / s, 141.2},
        {"foot length", (z.points[TipR].x - z.points[HeelR].x) / s, 26.3},
    };
    double landmarkError = 0;
    std::string landmarkInfo;
    for (const Landmark& l : landmarks) {
        landmarkError = std::max(landmarkError, std::abs(l.value - l.expected));
        landmarkInfo += (landmarkInfo.empty() ? "" : ", ") + std::string(l.name) + " " + fixed(l.value, 1);
    }
    ok("landmarks match ANSUR II (0.3 cm)", landmarkError < 0.3, landmarkInfo);

    // Handedness: facing right shows the right side, with the bat on the near side.
    Pose stand;
    stand.joints = namedPose("stand");
    Pose standLeft = stand;
    standLeft.yawDeg = -180;
    const Solved r0 = solve(body, stand);
    const Solved r1 = solve(body, standLeft);
    ok("facing right: right hand nearer (z smaller)", r0.bones[HandR].start.z < r0.bones[HandL].start.z,
       "zR " + fixed(r0.bones[HandR].start.z) + " zL " + fixed(r0.bones[HandL].start.z));
    ok("facing left: right hand farther", r1.bones[HandR].start.z > r1.bones[HandL].start.z,
       "zR " + fixed(r1.bones[HandR].start.z) + " zL " + fixed(r1.bones[HandL].start.z));
    const int bat = body.attachment("bat");
    ok("bat in the right hand", bat >= 0 && math::length(r0.attachments[static_cast<std::size_t>(bat)].grip -
                                                         r0.bones[HandR].start) < 9 * s);
    ok("facing right: forward is +x", math::rotate(r0.bones[Pelvis].rotation, {1, 0, 0}).x > 0.99);
    Pose toViewer;
    toViewer.yawDeg = -90;
    const Vec3 forward = math::rotate(solve(body, toViewer).bones[Pelvis].rotation, {1, 0, 0});
    ok("turn (yaw -90) faces the viewer", forward.z < -0.99, "forward z " + fixed(forward.z));

    // Symmetry of the zero pose (facing right the mirror is z -> -z).
    double symmetry = 0;
    for (int b = ClavicleR; b <= ToesR; ++b) {
        const auto right = static_cast<std::size_t>(b);
        const auto left = static_cast<std::size_t>(sided(static_cast<Bone>(b), Side::Left));
        symmetry = std::max(symmetry, mirrorError(z.bones[right].end, z.bones[left].end));
    }
    ok("left / right mirror symmetry", symmetry < 1e-9, "max error " + scientific(symmetry));

    // Mirrored parameters give mirrored poses.
    Pose onRight;
    Pose onLeft;
    onRight.joints[UpperarmR] = onLeft.joints[UpperarmL] = {40, 30, 20};
    onRight.joints[ForearmR] = onLeft.joints[ForearmL] = {50, 0, 30};
    onRight.joints[ThighR] = onLeft.joints[ThighL] = {30, 20, -10};
    const Solved pr = solve(body, onRight, plain);
    const Solved pl = solve(body, onLeft, plain);
    double mirror = 0;
    for (const Bone b : {HandR, ForearmR, ShankR}) {
        mirror = std::max(mirror, mirrorError(pr.bones[b].end, pl.bones[sided(b, Side::Left)].end));
    }
    ok("mirrored parameters -> mirrored pose", mirror < 1e-9, "max error " + scientific(mirror));

    // Limits: random parameters clamp into range, clamping is idempotent, in-range parameters round-trip.
    int outOfRange = 0;
    int changed = 0;
    int mismatched = 0;
    long long seed = 7;
    const auto rnd = [&] {
        seed = seed * 16807 % 2147483647;
        return static_cast<double>(seed) / 2147483647.0;
    };
    for (int i = 0; i < 400; ++i) {
        for (const rig::Bone& b : body.skeleton().bones()) {
            if (!b.dof || b.free) {
                continue;
            }
            const double pa = (rnd() - 0.5) * 400;
            const double pb = (rnd() - 0.5) * 400;
            const double pt = (rnd() - 0.5) * 300;
            const double qx = rnd() - 0.5;
            const double qy = rnd() - 0.5;
            const double qz = rnd() - 0.5;
            const double qw = rnd() - 0.5;
            const Quat q1 = rig::clampQuat(b, math::normalized(Quat{qx, qy, qz, qw}));
            const rig::JointParams c = rig::clampParams(b, {pa, pb, pt});
            const rig::Dof& d = *b.dof;
            if (c[2] < d.t.minDeg - 1e-6 || c[2] > d.t.maxDeg + 1e-6 || c[0] < d.a.minDeg - 1e-6 ||
                c[0] > d.a.maxDeg + 1e-6 || c[1] < d.b.minDeg - 1e-6 || c[1] > d.b.maxDeg + 1e-6) {
                ++outOfRange;
            }
            const Quat q2 = rig::clampQuat(b, q1);
            if (std::abs(std::abs(q1.x * q2.x + q1.y * q2.y + q1.z * q2.z + q1.w * q2.w) - 1) > 1e-6) {
                ++changed;
            }
            const rig::JointParams back = rig::quatToParams(b, rig::paramsToQuat(b, c));
            if (std::abs(back[0] - c[0]) + std::abs(back[1] - c[1]) + std::abs(back[2] - c[2]) > 1e-6) {
                ++mismatched;
            }
        }
    }
    ok("limits: clamped parameters in range", outOfRange == 0, std::to_string(outOfRange) + " out of range");
    ok("limits: clamping is idempotent", changed == 0, std::to_string(changed) + " changed");
    ok("parameters round-trip", mismatched == 0, std::to_string(mismatched) + " mismatches");

    // Whole-body centre of mass of a standing woman: about 0.55 of stature above the floor.
    const Solved st = solve(body, grounded(body, stand, 0, 0));
    const double comHeight = -st.bodyCentreOfMass.y / s / 175;
    ok("body centre of mass at 0.53-0.58 of stature", comHeight > 0.53 && comHeight < 0.58,
       fixed(comHeight, 3) + " (with props " + fixed(-st.centreOfMass.y / s / 175, 3) + ")");
    ok("body mass 65 kg", std::abs(st.bodyMass - 65) < 0.05, fixed(st.bodyMass) + " kg");
    return res;
}

std::vector<SelfTestResult> selfTest() {
    return selfTestBody();
}

} // namespace prkos::biped
