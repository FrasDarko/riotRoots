#include "prkos/motion/biped/wall.hpp"

#include "common.hpp"
#include "limbs.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/motion/rig/ik.hpp"
#include "prkos/motion/rig/skeleton.hpp"
#include "wallProps.hpp"

#include <array>
#include <cmath>
#include <utility>

namespace prkos::biped {

using math::Quat;
using math::smoothstep;
using math::Vec3;

void wallStart(WallState& state, std::optional<WallEntry> entry) {
    state = WallState{};
    state.entry = std::move(entry);
}

// Measure each contact at its own height. Keep the weight on the back and the empty hand,
// leaving the knees out in front and room for the bat to move independently.
Pose bracedSlide(const Body& body, WallState& state, const WallInput& in) {
    const double side = in.side < 0 ? -1 : 1;
    state.params = {side, Side::Left};
    const auto face = [&](double y) {
        const auto x = in.surface ? (*in.surface)(y) : std::nullopt;
        return x.value_or(in.edge.value_or(in.x + side * 9));
    };
    const double cm = body.unitsPerCm(), hipY = in.y - 80 * cm;
    Pose pose;
    pose.joints = in.base ? *in.base : namedPose("stand");
    pose.yawDeg = side > 0 ? -180 : 0;
    pose.root = {face(hipY) - side * 16 * cm, hipY, 0};
    pose.joints[Pelvis] = {};
    pose.joints[Spine1] = {-4, 0, 0};
    pose.joints[Spine2] = {4, 0, 0};
    pose.joints[Spine3] = {6, 0, 0};
    pose.joints[Neck] = {8, 0, 0};
    pose.joints[UpperarmR] = {48, 28, 0};
    pose.joints[ForearmR] = {37, 0, 55};
    const Solved base = solve(body, pose, {.cheat = in.cheat});
    const auto reach = [&](Bone upper, Bone lower, math::Vec3 target, math::Vec3 pole, double bend) {
        const auto limb = rig::twoBone(body.skeleton(), base, upper, lower, target, pole, bend);
        pose.setRotation(upper, limb.upper);
        pose.setRotation(lower, limb.lower);
    };
    for (Side s : sides) {
        const auto thigh = sided(ThighR, s);
        const bool right = s == Side::Right;
        const double y = in.y - (right ? 16 : 39) * cm;
        reach(thigh, sided(ShankR, s), {face(y) - side * 10 * cm, y, base.bones[thigh].start.z},
              {-side, 0, right ? -.18 : .18}, 1);
        pose.joints[sided(FootR, s)] = {24, 0, 0};
    }
    const auto shoulder = base.bones[UpperarmL].start;
    const double y = shoulder.y + (side > 0 ? 48 : 40) * cm;
    reach(UpperarmL, ForearmL, {face(y) - side * 2.8 * cm, y, shoulder.z - side * 12 * cm},
          {side > 0 ? .9 : -.55, 0, -side}, -1);
    pose.curl[index(Side::Left)] = .2;
    return pose;
}

Pose wall(const Body& body, const Tuning& tuning, WallState& st, const WallInput& in) {
    const Tuning::Wall& W = tuning.wall;
    const double S = body.unitsPerCm();
    const double yaw = in.yawDeg;
    const SolveOptions fo{.cheat = in.cheat};
    const std::array<rig::JointParams, rig::maxBones> base = in.base ? *in.base : namedPose("stand");
    const double side = in.side != 0 && !std::isnan(in.side) ? in.side : 1;
    const double dt = in.dtSeconds;
    st.tSeconds = st.tSeconds + dt;
    std::array<rig::JointParams, rig::maxBones> j = base;
    detail::leanTrunk(j, W.lean);
    Pose standing;
    standing.joints = base;
    standing.yawDeg = yaw;
    const Solved tplR = solve(body, grounded(body, standing, in.x, in.y, fo), fo);
    const Vec3 comT = tplR.centreOfMass;
    const auto pitchOf = [&](Quat footWorld, Side s) { return detail::footPitch(body, footWorld, s, side); };
    // The entry: where the last pose had the shoe tips, relative to its box, their pitch (as legToTip
    // measures it, against the standing foot's) and the toes; its knees and its pelvis.
    if (st.entry && !st.from) {
        const WallEntry& P = *st.entry;
        const Solved rp = solve(body, P.pose, fo);
        const auto par = [&](Bone b) {
            return P.pose.hasRotation(b) ? rig::quatToParams(body.bone(b), P.pose.rotations[b])
                                         : P.pose.joints[b];
        };
        WallFrom from;
        from.pelvis = par(Pelvis);
        for (const Side s : sides) {
            const std::size_t i = index(s);
            const Vec3 tp = rp.points[sided(TipR, s)];
            from.tip[i] = {tp.x - P.x, tp.y - P.y};
            from.pitchDeg[i] = pitchOf(rp.bones[sided(FootR, s)].rotation, s) -
                               pitchOf(tplR.bones[sided(FootR, s)].rotation, s);
            from.toesDeg[i] = par(sided(ToesR, s)).x;
            from.knee[i] = detail::kneeDirection(rp, s);
        }
        st.from = from;
    }
    const double wE = st.from ? smoothstep(st.tSeconds / W.enter) : 1;
    WallFrom* F = st.from ? &*st.from : nullptr;
    for (const Side s : sides) {
        const std::size_t i = index(s);
        j[sided(ThighR, s)] = {W.legs[0], base[sided(ThighR, s)].y, 0};
        j[sided(ShankR, s)] = {W.legs[1], 0, 0};
        j[sided(FootR, s)] = {W.legs[2], 0, 0};
        j[sided(ToesR, s)] = {F ? F->toesDeg[i] + (W.toes - F->toesDeg[i]) * wE : W.toes, 0, 0};
    }
    // Entering, the pelvis from its angles and the root from its place relative to the box as the last pose
    // had them, into the slide's by wE (the legs and the arm are solved after).
    if (F && wE < 1) {
        j[Pelvis] = math::lerp(F->pelvis, j[Pelvis], wE);
    }
    const double spinE = st.entry && st.entry->spin != 0 && !std::isnan(st.entry->spin)
                             ? st.entry->spin * (1 - smoothstep(st.tSeconds / st.entry->spinSeconds))
                             : 0;
    // The wall's surface at a height: given, else the box's side.
    const auto surf = [&](double yy) {
        const std::optional<double> sx = in.surface ? (*in.surface)(yy) : std::nullopt;
        return sx ? *sx : in.edge ? *in.edge : in.x + side * 9;
    };
    // The planted arm: the shoulder nearer the wall, kept for the slide.
    if (!st.arm) {
        const auto g = [&](Side s) {
            const Vec3 p = tplR.bones[sided(UpperarmR, s)].start;
            return (surf(p.y) - p.x) * side;
        };
        st.arm = g(Side::Right) <= g(Side::Left) ? Side::Right : Side::Left;
    }
    const Side pa = *st.arm;
    const Side fa = other(pa);
    j[sided(UpperarmR, pa)] = {W.armPlant[0], W.armPlant[1], W.armPlant[2]};
    j[sided(ForearmR, pa)] = {W.armPlant[3], 0, base[sided(ForearmR, pa)].z};
    j[sided(UpperarmR, fa)] = {W.armFree[0], W.armFree[1], W.armFree[2]};
    j[sided(ForearmR, fa)] = {W.armFree[3], 0,
                              base[sided(ForearmR, fa)].z + (body.held(fa) != nullptr ? W.twistFree : 0)};
    const bool palmP = body.held(pa) == nullptr;
    Pose pose;
    pose.joints = j;
    pose.yawDeg = yaw;
    pose.root = {0, 0, 0};
    pose.spin = spinE;
    Solved r;
    // The centre of mass where the standing body's is over the box; entering, the root from the last pose's.
    const auto placeRoot = [&] {
        pose.root = pose.root + (comT - r.centreOfMass);
        if (F && !F->root) {
            const WallEntry& P0 = *st.entry;
            F->root = Vec3{P0.pose.root.x - P0.x - (pose.root.x - in.x),
                           P0.pose.root.y - P0.y - (pose.root.y - in.y), P0.pose.root.z - pose.root.z};
        }
        if (F && wE < 1) {
            pose.root = math::madd(pose.root, *F->root, 1 - wE);
        }
    };
    r = solve(body, pose, fo);
    placeRoot();
    r = solve(body, pose, fo);
    // The feet: the shoe tip on the wall, the pitch about her lateral axis the nearest to `pitch` the ankle
    // allows; the planted arm: the wrist on the wall above the shoulder, the elbow down and away from it (an
    // empty hand's wrist off it by the palm). Twice: the limbs placed, the root moved by what they moved the
    // centre of mass, the limbs again.
    const auto limbs = [&] {
        const auto hipGap = [&](Side s) {
            const Vec3 p = r.bones[sided(ThighR, s)].start;
            return (surf(p.y) - p.x) * side;
        };
        const Side hi = hipGap(Side::Right) >= hipGap(Side::Left) ? Side::Right : Side::Left;
        const auto depth = [&](Vec3 pt, double radiusCm) {
            return radiusCm - (surf(pt.y) - pt.x) * side / S;
        };
        for (const Side s : sides) {
            const std::size_t i = index(s);
            const double yT = in.y - W.feet[s == hi ? 0 : 1] * S;
            Vec3 T{surf(yT) - side * W.off * S, yT, r.points[sided(TipR, s)].z};
            // Entering: from where the tip was, on the open side of the wall all the way.
            if (F && wE < 1) {
                T.x = in.x + F->tip[i].x + (T.x - in.x - F->tip[i].x) * wE;
                T.y = in.y + F->tip[i].y + (T.y - in.y - F->tip[i].y) * wE;
                const double lim = surf(T.y) - side * W.off * S;
                if ((T.x - lim) * side > 0) {
                    T.x = lim;
                }
            }
            const detail::LegToTip o{.solve = fo,
                                     .side = side,
                                     .templateFoot = tplR.bones[sided(FootR, s)].rotation,
                                     .pitchDeg =
                                         F ? F->pitchDeg[i] + (W.pitch - F->pitchDeg[i]) * wE : W.pitch,
                                     .out = W.knee,
                                     .into = {side, 0, 0},
                                     .pole0 = F ? F->knee[i] : std::nullopt,
                                     .w = wE};
            detail::legToTip(body, r, pose, s, T, o, depth);
        }
        constexpr std::array<double, 1> ladder{0};
        detail::armToWrist(
            body, r, pose, fo, pa,
            [&](const Solved& ra) {
                const Vec3 sh = ra.bones[sided(UpperarmR, pa)].start;
                const double yW = sh.y - W.wrist * S;
                return Vec3{surf(yW) - side * (palmP ? W.palm : W.offArm) * S, yW, sh.z};
            },
            [&](double /*k*/) { return Vec3{-side * 0.4, 1, 0}; }, ladder, std::nullopt, nullptr);
    };
    limbs();
    r = solve(body, pose, fo);
    placeRoot();
    pose.direct = 0;
    r = solve(body, pose, fo);
    limbs();
    // An empty planted hand: the palm laid on the wall, the fingers up (from the last frame's).
    if (palmP) {
        r = solve(body, pose, fo);
        const Bone fid = sided(ForearmR, pa);
        const Bone hid = sided(HandR, pa);
        const rig::JointParams fp =
            pose.hasRotation(fid) ? rig::quatToParams(body.bone(fid), pose.rotations[fid]) : pose.joints[fid];
        const rig::JointParams h0 = pose.joints[hid];
        const WristAngles ref = st.palm ? *st.palm : WristAngles{h0.x, h0.y, fp.z};
        const WristAngles a = detail::layPalm(body, pa, r.bones[sided(UpperarmR, pa)].rotation, {fp.x, fp.y},
                                              h0.z, {0, -1, 0}, {side, 0, 0}, ref, 180);
        st.palm = a;
        pose.clearRotation(fid);
        pose.joints[fid] = {fp.x, fp.y, a.w};
        pose.joints[hid] = {a.f, a.d, h0.z};
        pose.curl = {};
        pose.curl[index(pa)] = W.curl;
    }
    // What the hands hold off the wall and, in the picture, off the face (the planted fist is above the
    // shoulder: what it holds would cross it).
    r = solve(body, pose, fo);
    detail::clearPropsOfObstacle(
        body, tuning, r, pose, st.prop, st.tSeconds > dt ? dt : 1, in.projection,
        [&](Vec3 c, double radiusCm) { return (c.x - surf(c.y)) * side + radiusCm * S; });
    st.params = {side, pa};
    return pose;
}

} // namespace prkos::biped
