#include "prkos/motion/biped/slide.hpp"

#include "common.hpp"
#include "limbs.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/motion/rig/skeleton.hpp"
#include "wallProps.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace prkos::biped {

using math::Quat;
using math::smoothstep;
using math::Vec3;

namespace {

constexpr double pi = std::numbers::pi;

bool isArmBone(Bone b) {
    return b == ClavicleR || b == UpperarmR || b == ForearmR || b == HandR || b == ClavicleL ||
           b == UpperarmL || b == ForearmL || b == HandL;
}

} // namespace

void slideStart(const Body& body, const Tuning& tuning, SlideState& st, const SlideStartInput& in) {
    st = SlideState{};
    const std::optional<Pose>& pp = in.prevPose;
    if (pp && in.prevX) {
        const double prevX = *in.prevX;
        const double prevY = in.prevY ? *in.prevY : std::numeric_limits<double>::quiet_NaN();
        SlideFrom from;
        from.root = {pp->root.x - prevX, pp->root.y - prevY, pp->root.z};
        for (const Bone id : tuning.slideIds) {
            from.rotation[id] =
                pp->hasRotation(id)
                    ? pp->rotations[id]
                    : rig::clampQuat(body.bone(id), rig::paramsToQuat(body.bone(id), pp->joints[id]));
        }
        for (const Bone id : tuning.trunkIds) {
            from.joints[id] =
                pp->hasRotation(id) ? rig::quatToParams(body.bone(id), pp->rotations[id]) : pp->joints[id];
        }
        // The shoe tips, with the box: the feet go from there to their places on the slope, kept above it.
        const Solved r = solve(body, *pp, {.cheat = in.cheat});
        for (const Side s : sides) {
            const Vec3 tp = r.points[sided(TipR, s)];
            from.tip[index(s)] = {tp.x - prevX, tp.y - prevY, tp.z};
        }
        st.from = from;
    }
}

Pose slide(const Body& body, const Tuning& tuning, SlideState& st, const SlideInput& in) {
    const Tuning::Slide& C = tuning.slide;
    const double S = body.unitsPerCm();
    const double yaw = in.yawDeg;
    const SolveOptions fo{.cheat = in.cheat};
    const std::array<rig::JointParams, rig::maxBones> base = in.base ? *in.base : namedPose("stand");
    const double side = in.side != 0 && !std::isnan(in.side) ? in.side : 1;
    const double dt = in.dtSeconds;
    const double d2r = detail::degToRad;
    const double x = in.x;
    const double y = in.y;
    st.tSeconds = st.tSeconds + dt;
    const auto surf = [&](double xx) {
        const std::optional<double> g = in.surface ? (*in.surface)(xx, y) : std::nullopt;
        return g ? *g : y;
    };
    // The slope: a line through the surface over +-12 units about the box's centre (followed in ~0.1 s).
    double sx = 0;
    double sy = 0;
    double sxx = 0;
    double sxy = 0;
    double n0 = 0;
    for (int k = -12; k <= 12; k += 2) {
        const std::optional<double> g = in.surface ? (*in.surface)(x + k, y) : std::nullopt;
        if (!g) {
            continue;
        }
        sx += k;
        sy += *g;
        sxx += k * k;
        sxy += k * *g;
        n0++;
    }
    const double slope = n0 >= 3 && n0 * sxx - sx * sx > 0 ? (n0 * sxy - sx * sy) / (n0 * sxx - sx * sx) : 0;
    const double angT = std::max(0.0, std::min(70.0, std::atan(slope * side) / d2r)) * d2r;
    st.angleRad =
        !st.angleRad || !(dt > 0) ? angT : *st.angleRad + (angT - *st.angleRad) * (1 - std::exp(-dt / 0.1));
    const double ang = *st.angleRad;
    const Vec3 tD{side * std::cos(ang), std::sin(ang), 0};
    const Vec3 nU{side * std::sin(ang), -std::cos(ang), 0};
    const double groundY = surf(x);
    std::array<rig::JointParams, rig::maxBones> j = base;
    // The balance: the arms wheel in two waves out of step, the trunk sways against them.
    const Tuning::Slide::Wave& W = C.wave;
    const double t = st.tSeconds;
    const double w1 = std::sin(2 * pi * W.hz[0] * t);
    const double w2 = std::sin(2 * pi * W.hz[1] * t + 1.7);
    const double w3 = std::sin(2 * pi * W.hz[0] * t + 2.4);
    detail::leanTrunk(j, C.lean[0] + C.lean[1] * ang / d2r);
    j[Spine2].y += W.sway * w2 * 0.6;
    j[Spine3].y += W.sway * w2 * 0.4;
    const double w4 = std::sin(2 * pi * W.hz[0] * t + pi + 0.6);
    j[UpperarmR] = {C.arms[0] + W.flex * w1, C.arms[1] + W.abd * w2, C.arms[2]};
    j[ForearmR] = {C.arms[3] + 15 * w3, 0, base[ForearmR].z};
    j[UpperarmL] = {C.arms[0] + W.flex * w4, C.arms[1] - W.abd * w2, C.arms[2]};
    j[ForearmL] = {C.arms[3] - 15 * w1, 0, base[ForearmL].z};
    for (const Side s : sides) {
        j[sided(ToesR, s)] = {0, 0, 0};
    }
    // The start: from the last pose - the trunk and the pelvis over the box here, the feet below, the arms
    // after them - in enterT s.
    const double kE = st.from ? smoothstep(st.tSeconds / C.enterT) : 1;
    if (kE < 1) {
        for (const Bone id : tuning.trunkIds) {
            j[id] = math::lerp(st.from->joints[id], j[id], kE);
        }
    }
    Pose pose;
    pose.joints = j;
    pose.yawDeg = yaw;
    pose.root = {0, 0, 0};
    Pose standing;
    standing.joints = base;
    standing.yawDeg = yaw;
    const Pose tpl = grounded(body, standing, x, y, fo);
    const Solved tplR = solve(body, tpl, fo);
    // The pelvis: sitting back up the slope, bobbing with the heels' chatter; at least `clear` cm off the
    // slope along its normal.
    const double bob = W.bob * std::abs(std::sin(pi * W.bobHz * t));
    const double aD = ang / d2r;
    pose.root = {x + side * (C.back[0] + C.back[1] * aD) * S, groundY - (C.hip[0] + C.hip[1] * aD + bob) * S,
                 tpl.root.z};
    {
        const double dN = (surf(pose.root.x) - pose.root.y) / S * std::cos(ang);
        if (dN < C.clear) {
            pose.root = math::madd(pose.root, nU, (C.clear - dN) * S);
        }
    }
    if (kE < 1) {
        const Vec3 rel = st.from->root;
        pose.root = {pose.root.x + (x + rel.x - pose.root.x) * (1 - kE),
                     pose.root.y + (y + rel.y - pose.root.y) * (1 - kE), pose.root.z};
    }
    const Solved r = solve(body, pose, fo);
    // The legs: the heels on the slope, the soles toes up against it (the shoe tip's place from the heel's).
    const auto depth = [&](Vec3 pt, double radiusCm) {
        return radiusCm - (surf(pt.x) - pt.y) / S * std::cos(ang);
    };
    const double fl = 26.3;
    for (const Side s : sides) {
        const double a = C.heels[s == C.lead ? 0 : 1];
        const double hx = x + tD.x * a * S;
        const Vec3 heel{hx, surf(hx), r.points[sided(TipR, s)].z};
        // The sole's slope where the foot is: the ground under the heel and 18 cm on.
        const double hx2 = hx + side * 18 * S * std::cos(ang);
        const double aL = std::atan2(surf(hx2) - heel.y, std::abs(hx2 - hx));
        const Vec3 uL{side * std::cos(aL), std::sin(aL), 0};
        const Vec3 nL{side * std::sin(aL), -std::cos(aL), 0};
        const Vec3 fDir = uL * std::cos(C.pitch * d2r) + nL * std::sin(C.pitch * d2r);
        Vec3 T = math::madd(heel, fDir, fl * S);
        if (kE < 1) {
            const Vec3 f = st.from->tip[index(s)];
            T = math::lerp(Vec3{x + f.x, y + f.y, f.z}, T, kE);
            T.y = std::min(T.y, surf(T.x) - 0.5 * S);
        }
        const detail::LegToTip lo{.solve = fo,
                                  .side = side,
                                  .templateFoot = tplR.bones[sided(FootR, s)].rotation,
                                  .pitchDeg = C.pitch - aL / d2r,
                                  .out = C.knee,
                                  .into = math::normalized(Vec3{side, -0.6, 0})};
        detail::legToTip(body, r, pose, s, T, lo, depth);
        // The ankle short of the pitch or past it: the heel off its place - the tip moved off or onto the
        // slope by as much (down onto it only once the feet are there).
        for (int it = 0; it < 3; it++) {
            const Solved rf = solve(body, pose, fo);
            const Vec3 hp = rf.points[sided(HeelR, s)];
            const double dd = (hp.y - surf(hp.x)) * std::cos(aL);
            if (!(dd > 0.3 * S || (kE >= 1 && dd < -0.3 * S))) {
                break;
            }
            T = math::madd(T, nL, dd);
            detail::legToTip(body, r, pose, s, T, lo, depth);
        }
    }
    // Entering, the arms from the last pose's.
    if (kE < 1) {
        for (const Bone id : tuning.slideIds) {
            if (!isArmBone(id)) {
                continue;
            }
            const Quat qa = st.from->rotation[id];
            const Quat qb =
                pose.hasRotation(id)
                    ? pose.rotations[id]
                    : rig::clampQuat(body.bone(id), rig::paramsToQuat(body.bone(id), pose.joints[id]));
            pose.setRotation(id, math::slerp(qa, qb, kE));
        }
    }
    // What the hands hold out of the slope and off the face.
    const Solved rp = solve(body, pose, fo);
    detail::clearPropsOfObstacle(body, tuning, rp, pose, st.prop, st.tSeconds > dt ? dt : 1, in.projection,
                                 [&](Vec3 c, double radiusCm) {
                                     const double g = surf(c.x);
                                     return radiusCm * S - (g - c.y) * std::cos(ang);
                                 });
    const Solved rEnd = solve(body, pose, fo);
    st.feet = std::array<Vec3, 2>{rEnd.bones[ShankR].end, rEnd.bones[ShankL].end};
    st.params = {ang / d2r, kE};
    return pose;
}

} // namespace prkos::biped
