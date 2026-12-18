#include "limbs.hpp"

#include "common.hpp"
#include "prkos/motion/rig/ik.hpp"

#include <cmath>
#include <limits>

namespace prkos::biped::detail {

using math::Quat;
using math::Vec3;

std::optional<Vec3> kneeDirection(const Solved& r, Side s) {
    const rig::BoneState& thigh = r.bones[sided(ThighR, s)];
    const Vec3 axis = math::normalized(r.bones[sided(ShankR, s)].end - thigh.start);
    const Vec3 x = math::rotate(thigh.rotation, {1, 0, 0});
    const Vec3 d = x - axis * math::dot(x, axis);
    if (!(math::length(d) > 1e-6)) {
        return std::nullopt;
    }
    return math::normalized(d);
}

double footPitch(const Body& body, Quat footWorld, Side s, double towardX) {
    const Vec3 v = math::rotate(footWorld, body.bone(sided(FootR, s)).to);
    return std::atan2(-v.y, v.x * towardX) * 180 / 3.14159265358979323846;
}

LegToTipResult legToTip(const Body& body, const Solved& r, Pose& pose, Side s, Vec3 tip, const LegToTip& o,
                        DepthQuery depth) {
    const rig::Skeleton& skeleton = body.skeleton();
    const double unitsPerCm = body.unitsPerCm();
    const Bone thighBone = sided(ThighR, s);
    const Bone shankBone = sided(ShankR, s);
    const Bone footBone = sided(FootR, s);
    const rig::Bone& fb = body.bone(footBone);
    const rig::Bone& tb = body.bone(sided(ToesR, s));
    // The shoe tip in the foot's frame (cm), the toes bent as the pose's joint parameters have them.
    const Vec3 tipF = tb.at + math::rotate(rig::paramsToQuat(tb, pose.joints[sided(ToesR, s)]),
                                           skeleton.points()[sided(TipR, s)].offset);
    Vec3 out = math::normalized(r.bones[thighBone].start - r.bones[Pelvis].start);
    out.y = 0;
    const auto pitchOf = [&](Quat footWorld) {
        const Vec3 v = math::rotate(footWorld, fb.to);
        return std::atan2(-v.y, v.x * o.side) / degToRad;
    };
    const double want = o.footWorld ? 0 : pitchOf(o.templateFoot) + o.pitchDeg;
    const double kneeRadius = body.spec().radii.thigh[1];
    const double footMin = fb.dof->a.minDeg;
    const double footMax = fb.dof->a.maxDeg;
    const Quat pelvis = r.bones[Pelvis].rotation;

    std::optional<LegToTipResult> best;
    for (const double turnOut : {1.0, 1.25, 1.6, 2.0, 2.5, 0.6, 0.3, 0.0, -0.4}) {
        const double ko = turnOut * o.out;
        rig::LimbRotations ik{};
        Quat qf{};
        // The pole: into the surface, turned out; coming in, from the knee's own direction into it by w.
        Vec3 pole = o.into + out * ko;
        if (o.pole0 && o.w < 1) {
            pole = *o.pole0 * ((1 - o.w) * math::length(pole)) + pole * o.w;
        }
        Quat shankWorld = r.bones[shankBone].rotation;
        if (o.footWorld) {
            // The foot's world rotation given: the ankle follows from the tip, one solve.
            ik = rig::twoBone(skeleton, r, thighBone, shankBone,
                              math::madd(tip, math::rotate(*o.footWorld, tipF), -unitsPerCm), pole, 1);
            qf = math::conjugate(pelvis * ik.upper * ik.lower) * *o.footWorld;
        } else {
            for (int it = 0; it < 10; ++it) {
                // The foot's dorsiflexion nearest the wanted pitch: every 2 deg, then every 0.1 deg about it.
                double bestA = 0;
                double bestE = std::numeric_limits<double>::infinity();
                for (double a = footMin; a <= footMax; a += 2) {
                    const double e = std::abs(pitchOf(shankWorld * rig::paramsToQuat(fb, {a, 0, 0})) - want);
                    if (e < bestE) {
                        bestE = e;
                        bestA = a;
                    }
                }
                for (double a = std::max(footMin, bestA - 1.9), a1 = std::min(footMax, bestA + 1.9); a <= a1;
                     a += 0.1) {
                    const double e = std::abs(pitchOf(shankWorld * rig::paramsToQuat(fb, {a, 0, 0})) - want);
                    if (e < bestE) {
                        bestE = e;
                        bestA = a;
                    }
                }
                qf = rig::paramsToQuat(fb, {bestA, 0, 0});
                const Vec3 ankle = math::madd(tip, math::rotate(shankWorld * qf, tipF), -unitsPerCm);
                ik = rig::twoBone(skeleton, r, thighBone, shankBone, ankle, pole, 1);
                const Quat shank2 = pelvis * ik.upper * ik.lower;
                const double moved =
                    math::length(math::rotate(shank2, tipF) - math::rotate(shankWorld, tipF));
                shankWorld = shank2;
                if (moved < 0.2 && it > 0) {
                    break;
                }
            }
        }
        // The joints' limits decide: where the clamped leg puts the knee and the tip.
        pose.setRotation(thighBone, ik.upper);
        pose.setRotation(shankBone, ik.lower);
        pose.setRotation(footBone, qf);
        const Solved rf = solve(body, pose, o.solve);
        const double kd = depth(rf.bones[thighBone].end, kneeRadius + 1);
        const double kneeIn = std::max(0.0, kd);
        const double tipOff = math::length(rf.points[sided(TipR, s)] - tip) / unitsPerCm;
        const double cost = kneeIn + 3 * tipOff;
        if (!best || cost < best->cost) {
            best = LegToTipResult{cost, kd, tipOff, ik.upper, ik.lower, qf};
        }
        if (kneeIn <= 0 && tipOff < 0.5) {
            break;
        }
    }
    pose.setRotation(thighBone, best->thigh);
    pose.setRotation(shankBone, best->shank);
    pose.setRotation(footBone, best->foot);
    return *best;
}

void armToWrist(const Body& body, const Solved& r, Pose& pose, const SolveOptions& options, Side s,
                FunctionRef<Vec3(const Solved&)> wrist, FunctionRef<Vec3(double k)> pole,
                std::span<const double> ladder, std::optional<DepthQuery> depth, ArmMemo* memo) {
    const rig::Skeleton& skeleton = body.skeleton();
    const double unitsPerCm = body.unitsPerCm();
    const double elbowRadius = body.spec().radii.upperarm[1];
    const Bone upper = sided(UpperarmR, s);
    const Bone lower = sided(ForearmR, s);
    // The IK three times over the new solve: the clavicle follows the arm and moves the shoulder.
    const auto reach = [&](double k) {
        Solved ra = r;
        rig::LimbRotations ika{};
        for (int it = 0; it < 3; ++it) {
            ika = rig::twoBone(skeleton, ra, upper, lower, wrist(ra), pole(k), -1);
            pose.setRotation(upper, ika.upper);
            pose.setRotation(lower, ika.lower);
            if (it < 2) {
                ra = solve(body, pose, options);
            }
        }
        return ika;
    };

    struct Best {
        double cost;
        rig::LimbRotations ika;
        double k;
    };
    std::optional<Best> best;
    bool keep = false;
    for (const double k : ladder) {
        const rig::LimbRotations ika = reach(k);
        // The joints' limits decide: the wrist where the clamped arm puts it.
        const Solved rf = solve(body, pose, options);
        const double off = math::length(rf.bones[lower].end - wrist(rf)) / unitsPerCm;
        const double d = depth ? std::max(0.0, (*depth)(rf.bones[upper].end, elbowRadius)) : 0;
        const double cost = d + off;
        const bool works = d <= 0 && off < 0.5;
        if (!best || cost < best->cost) {
            best = Best{cost, ika, k};
        }
        if (memo != nullptr && memo->k && k == *memo->k && works) {
            keep = true;
        }
        if (works) {
            break;
        }
    }
    if (memo != nullptr) {
        // The kept turn-out is higher than the first that works: tried too, as the loop ran up to it.
        if (memo->k && !keep && *memo->k > best->k &&
            std::find(ladder.begin(), ladder.end(), *memo->k) != ladder.end()) {
            const rig::LimbRotations ika =
                rig::twoBone(skeleton, r, upper, lower, wrist(r), pole(*memo->k), -1);
            pose.setRotation(upper, ika.upper);
            pose.setRotation(lower, ika.lower);
            const Solved rf = solve(body, pose, options);
            const double off = math::length(rf.bones[lower].end - wrist(rf)) / unitsPerCm;
            keep = off < 0.5 && (!depth || (*depth)(rf.bones[upper].end, elbowRadius) <= 0);
        }
        const double kT = keep && !memo->free ? *memo->k : best->k;
        memo->k = kT;
        reach(kT);
        return;
    }
    pose.setRotation(upper, best->ika.upper);
    pose.setRotation(lower, best->ika.lower);
}

WristAngles layPalm(const Body& body, Side s, Quat upperarmWorld, std::array<double, 2> forearmAB,
                    double wristTwist, Vec3 up, Vec3 into, WristAngles ref, double limitDeg) {
    const rig::Bone& hb = body.bone(sided(HandR, s));
    const rig::Bone& fb = body.bone(sided(ForearmR, s));
    const rig::Dof& hd = *hb.dof;
    const rig::Dof& fd = *fb.dof;
    const double m = s == Side::Left ? 1 : -1;
    const std::array<std::array<double, 2>, 3> box{
        {{std::max(hd.a.minDeg, ref.f - limitDeg), std::min(hd.a.maxDeg, ref.f + limitDeg)},
         {std::max(hd.b.minDeg, ref.d - limitDeg), std::min(hd.b.maxDeg, ref.d + limitDeg)},
         {std::max(fd.t.minDeg, ref.w - limitDeg), std::min(fd.t.maxDeg, ref.w + limitDeg)}}};
    const auto cost = [&](const std::array<double, 3>& a) {
        const Quat rh = upperarmWorld *
                        rig::clampQuat(fb, rig::paramsToQuat(fb, {forearmAB[0], forearmAB[1], a[2]})) *
                        rig::clampQuat(hb, rig::paramsToQuat(hb, {a[0], a[1], wristTwist}));
        const double df = a[0] - ref.f;
        const double dd = a[1] - ref.d;
        const double dw = a[2] - ref.w;
        return 2 - math::dot(math::normalized(math::rotate(rh, {0, -1, 0})), up) -
               math::dot(math::normalized(math::rotate(rh, {0, 0, m})), into) +
               4e-6 * (df * df + dd * dd + dw * dw);
    };
    std::array<double, 3> a{ref.f, ref.d, ref.w};
    descend<3>(a, box, cost, descendSteps);
    return {a[0], a[1], a[2]};
}

} // namespace prkos::biped::detail
