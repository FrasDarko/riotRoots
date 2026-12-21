// The swing drawn on top of a pose: the weight, the turns, the arms holding the handle, the legs back on the
// generator's ankles. Ported from the prototype's src/actor/swing.js (pose).
#include "prkos/motion/biped/swing.hpp"

#include "prkos/math/easing.hpp"
#include "prkos/motion/rig/ik.hpp"
#include "swingInternal.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::biped {

using math::Quat;
using math::Vec3;
using namespace detail;

namespace {

/// A held thing's axis in the hand frame turned `deg` about the palm's normal (the prototype's `batGrip`
/// applied to whatever the right hand holds).
Vec3 turnedAxis(const rig::AttachmentSpec& item, double deg) {
    const Vec3 d = item.direction;
    const double a = deg * swingDegToRad;
    const double c = std::cos(a);
    const double s = std::sin(a);
    return {c * d.x - s * d.y, s * d.x + c * d.y, d.z};
}

// Keep the load behind the shoulder and carry the finish across the body. The barrel
// opens in the picture as it sweeps down. Both accents are flat at the edges of the
// hitting arc, where the pose must agree with swingPlanBat, including its velocity.
SwingQuantities accent(const SwingTuning& tuning, const SwingState& st, double level) {
    SwingQuantities q = *st.Q;
    const double strength = std::clamp(level, 0.0, 1.0);
    // Chops can make contact up to 60 degrees before the aim.
    const double angle = q.b - st.contactB;
    const double back = strength * math::smoothstep((tuning.active[0] - angle) / 52);
    const double through = strength * math::smoothstep((angle - tuning.active[1]) / 48);
    const double forward = 1 - math::smoothstep(std::abs(st.frame - tuning.aim.fwd) / 48);
    q.sh += 4 * (through - back);
    q.dr += 5 * back + 2 * through;
    // Both arms are close to full reach in the two-handed load. Keep the
    // shoulders on their fitted path there and let the legs take the weight.
    const double coil = back * (1 - math::smoothstep(st.c / std::max(0.01, tuning.two[0])));
    q.pel += 9 * (through - coil);
    q.ch += 16 * (through - coil);
    q.fl += 6 * (coil - through);
    // At the same barrel angle the wind-up passes high, the downswing passes low.
    const double drop = math::smoothstep((q.a + 67) / 52);
    q.eb += forward * (12 * coil - 24 * drop * back * st.tw + 7 * through);
    return q;
}

} // namespace

Pose swingPose(const Body& body, const Tuning& tuning, const SwingTuning& K, SwingState& st, const Pose& base,
               const SwingPoseInput& inp) {
    const rig::Skeleton& skeleton = body.skeleton();
    const double S = body.unitsPerCm();
    // (in the air and walking: shares followed over 0.1 s - a landing does not switch the layer's body in a
    // frame; followed with the swing out too, so a strike that starts plans with the body it has)
    const double dt = inp.dtSeconds;
    const double ek = dt > 0 ? 1 - std::exp(-dt / 0.1) : 1;
    st.airK = !st.airK ? (inp.air ? 1.0 : 0.0) : *st.airK + ((inp.air ? 1.0 : 0.0) - *st.airK) * ek;
    st.movK = !st.movK ? (inp.moving ? 1.0 : 0.0) : *st.movK + ((inp.moving ? 1.0 : 0.0) - *st.movK) * ek;
    if (!(st.w > 1e-4) || !st.Q) {
        // (out: the body's frame alone, when asked - for the strike a tap would make, strikePlan / planBat)
        st.drawn.reset();
        if (inp.wantFrame) {
            const Solved rb = solve(body, base, inp.solve);
            st.bodyFrame = SwingFrame{math::lerp(rb.bones[UpperarmR].start, rb.bones[UpperarmL].start, 0.5),
                                      rb.worldRotation,
                                      S,
                                      (1 - *st.airK) * (1 - *st.movK),
                                      {}};
        } else {
            st.bodyFrame.reset();
        }
        return base;
    }
    const double w = st.w;
    const SwingQuantities Qc = accent(K, st, inp.styleLevel);
    const SwingPlane P = swingPlane(K, st.frame);
    const double airK = *st.airK;
    const double standK = (1 - airK) * (1 - *st.movK);
    const Solved rb = solve(body, base, inp.solve);
    const Quat Rh = rb.worldRotation;
    const auto M = [&](Vec3 v) { return math::rotate(Rh, v); };
    const auto par = [&](const Pose& ps, Bone id) {
        return ps.hasRotation(id)
                   ? rig::quatToParams(body.bone(id), ps.rotations[static_cast<std::size_t>(id)])
                   : ps.joints[static_cast<std::size_t>(id)];
    };
    // THE BODY: the weight (standing), the pelvis's turn (the same walking, running and in the air - there
    // the legs swing round with it: a game's licence, the angular momentum would turn them against the
    // chest [D]; the arms' reach is the chest's), the trunk's twist between them (spine1 5 : spine2 12 :
    // spine3 15 deg of range), its flexion; the head on the target (turned back by the chest's turn, pitched
    // toward the aim). Built at the weight k: at 1 the arms are solved on it, at w it is shown - the arms'
    // solution blended into the base's by w joint by joint, so the way in and out is a blend of two
    // reachable poses.
    const Vec3 shift1 = M({Qc.sh, -Qc.dr, 0}) * (S * standK);
    const double dP = Qc.pel;
    const double sep = 30 * std::tanh((Qc.ch - dP) / 30);
    const double look = -0.8 * Qc.ch;
    const double pitch = -0.45 * (st.frame - K.aim.fwd) - 0.5 * Qc.fl;
    const auto bodyAt = [&](double k) {
        Pose o = base;
        const Quat qp = base.hasRotation(Pelvis) ? base.rotations[Pelvis]
                                                 : rig::paramsToQuat(body.bone(Pelvis), base.joints[Pelvis]);
        o.setRotation(Pelvis, math::rotY(dP * k * swingDegToRad) * qp);
        const auto addJ = [&](Bone id, Vec3 add) {
            const Vec3 p = par(base, id);
            o.joints[static_cast<std::size_t>(id)] = {p.x + add.x * k, p.y + add.y * k, p.z + add.z * k};
            o.clearRotation(id);
        };
        addJ(Spine1, {0.35 * Qc.fl, 0, sep * 5 / 32});
        addJ(Spine2, {0.35 * Qc.fl, 0, sep * 12 / 32});
        addJ(Spine3, {0.3 * Qc.fl, 0, sep * 15 / 32});
        addJ(Neck, {0.4 * pitch, 0, 0.3 * look});
        addJ(Head, {0.6 * pitch, 0, 0.7 * look});
        o.root = base.root + shift1 * k;
        return o;
    };
    Pose sp = bodyAt(w);
    // On the way in, even a small remainder changes the arm solver's seed for
    // the active frames. The recovery can share the body as it starts to fade.
    const bool sameBody = w >= 1 || (st.phase == SwingPhase::Off && w > 0.999);
    Pose sp1Own;
    if (!sameBody) {
        sp1Own = bodyAt(1);
    }
    Pose& sp1 = sameBody ? sp : sp1Own;
    // The air: the body against an overhead swing (its share of the plane in the picture's) - a turn of the
    // whole of it, shown at w, the arms solved on it whole (the body they are solved on lost it as the way
    // out began: both arms over to another answer in a frame, 23000 m/s^2 at 1/10 x).
    if (airK > 0 && st.spin0 && st.phase != SwingPhase::Wind) {
        const double spin =
            airK * K.airSpin * (Qc.b - *st.spin0) * swingDegToRad * std::sin(P.psi * swingDegToRad);
        sp.spin = base.spin + spin * w;
        if (!sameBody) {
            sp1.spin = base.spin + spin;
        }
    }
    // Keep the generator's footfalls in motion. Standing, take a small step with the
    // second hand's arrival, then roll the back foot around its planted toe.
    if (airK < 1) {
        const Solved r1 = solve(body, sp, inp.solve);
        const double stance = standK * inp.styleLevel;
        const double step = st.tw * w;
        const double push =
            stance * step *
            math::smoothstep((Qc.b - st.contactB - K.active[0]) / std::max(1.0, K.active[1] - K.active[0]));
        for (const Side s : sides) {
            const Bone thigh = sided(ThighR, s);
            const Bone shank = sided(ShankR, s);
            const Bone foot = sided(FootR, s);
            Vec3 A = rb.bones[static_cast<std::size_t>(shank)].end;
            Quat footTurn = rb.bones[static_cast<std::size_t>(foot)].rotation;
            if (s == Side::Left) {
                A = A + M({17 * math::smoothstep(step), 5 * math::bell(step), 0}) * (S * stance);
            } else if (push > 0) {
                const Vec3 toe = rb.points[TipR];
                const Quat roll = math::rotZ(-16 * push * swingDegToRad);
                const Quat turned = footTurn * roll;
                A = toe + math::rotate(turned * math::conjugate(footTurn), A - toe);
                footTurn = turned;
            }
            const Vec3 H = rb.bones[static_cast<std::size_t>(thigh)].start;
            const Vec3 Kn = rb.bones[static_cast<std::size_t>(thigh)].end;
            const Vec3 ax = math::normalized(A - H);
            const Vec3 kv = Kn - H;
            const Vec3 pv = kv - ax * math::dot(kv, ax);
            const Vec3 forward = M({1, 0, 0});
            const Vec3 bend = math::length(pv) > 1e-6 ? math::normalized(pv) : forward;
            // A knee carried from the base can be behind the new hip-ankle line.
            const Vec3 pole = math::lerp(bend, forward, math::smoothstep(stance * step * 3));
            const rig::LimbRotations ik = rig::twoBone(skeleton, r1, thigh, shank, A, pole, 1);
            const Quat qT = ik.upper;
            const Quat qS = ik.lower;
            const Quat Rsh = r1.bones[Pelvis].rotation * qT * qS;
            const Quat qFt = math::conjugate(Rsh) * footTurn;
            if (airK > 0) { // (leaving or reaching the ground: the IK's legs into the base's by the share on
                            // the ground)
                const auto bl = [&](Bone id, Quat qa) {
                    const Vec3 p = par(base, id);
                    const Vec3 t = rig::quatToParams(body.bone(id), qa);
                    return rig::paramsToQuat(body.bone(id),
                                             {p.x + (t.x - p.x) * (1 - airK), p.y + (t.y - p.y) * (1 - airK),
                                              p.z + (t.z - p.z) * (1 - airK)});
                };
                sp.setRotation(thigh, bl(thigh, qT));
                sp.setRotation(shank, bl(shank, qS));
                sp.setRotation(foot, bl(foot, qFt));
            } else {
                sp.setRotation(thigh, qT);
                sp.setRotation(shank, qS);
                sp.setRotation(foot, qFt);
            }
        }
    }
    Solved r = solve(body, sp1, inp.solve);
    const Vec3 centre = math::lerp(rb.bones[UpperarmR].start, rb.bones[UpperarmL].start, 0.5);
    // THE BAT: the hands' grip point and the bat's direction in the plane's frame, from the shoulders'
    // midpoint.
    const Vec3 C = centre + shift1;
    const Vec3 n = M(P.n);
    const Vec3 G = (C + M(planeDirection(P, Qc.a, Qc.e)) * (Qc.r * S)) + n * (-K.drop * S);
    const Vec3 d = math::normalized(M(planeDirection(P, Qc.b, Qc.eb)));
    // (the plan's ground check, once a strike starts: the follow-through shortened so the tip stays off the
    // floor as drawn - a chop on the ground)
    if (st.planPending && st.phase == SwingPhase::Strike && inp.groundY && airK < 0.5) {
        swingGroundPlan(body, K, st.strike, SwingFrame{centre, Rh, S, standK, {}}, *inp.groundY,
                        inp.projection);
    }
    st.planPending = false;
    const int held = body.heldIndex(Side::Right);
    const rig::AttachmentSpec& pd = *body.held(Side::Right);
    const Vec3 hA = turnedAxis(pd, K.grip);
    const SwingArmMemory pr = st.prev;
    const Vec3 poleR = M({-0.3, -1, 0.6});
    const Vec3 poleL = M({-0.3, -1, -0.6});
    const Vec3 gL = mirrored(pd.grip, Side::Left);
    // (a frame longer than 1/120 s: solved first for the targets on the way from the last frame's - the grip
    // from the shoulders' midpoint - to this one's, at most 1/120 s apart, so the answer goes the way it goes
    // at 120 Hz; from the last frame's alone the search could end in another answer's basin - at 60 Hz the
    // roll 64 deg in a frame, the arm 10 deg past its range [D])
    const int nSub =
        pr.R && pr.G && dt > 1.0 / 110 ? std::min(6, static_cast<int>(std::ceil(dt * 120 - 1e-6))) : 1;
    const double box = pr.R ? (dt > 0 ? math::clamp(K.armRate * dt / nSub, 4, 60) : 30) : 180;
    SwingArmAngles sR = pr.R ? *pr.R : SwingArmAngles{0, 0};
    std::optional<SwingArmAngles> sL = pr.L;
    for (int i = 1; i < nSub; ++i) {
        const double f = static_cast<double>(i) / nSub;
        const Vec3 Gi = C + math::lerp(*pr.G, G - C, f);
        const Vec3 di = math::normalized(math::lerp(pr.d, d, f));
        const ArmSolution a = holdArm(body, K, r, Side::Right, Gi, di, n, hA, pd.grip, poleR, sR, box);
        sR = {a.phi, a.sig};
        if (st.tw > 0.001 && sL) {
            const ArmSolution b = holdArm(body, K, r, Side::Left, math::madd(Gi, di, -K.gap * S), di,
                                          n * -1.0, hA, gL, poleL, *sL, box);
            sL = SwingArmAngles{b.phi, b.sig};
        }
    }
    ArmSolution aR = holdArm(body, K, r, Side::Right, G, d, n, hA, pd.grip, poleR, sR, box);
    const Vec3 GL = math::madd(G, d, -K.gap * S);
    std::optional<ArmSolution> aL;
    if (st.tw > 0.001) {
        aL = holdArm(body, K, r, Side::Left, GL, d, n * -1.0, hA, gL, poleL, sL ? *sL : SwingArmAngles{0, 0},
                     sL ? box : 180);
    }
    // (the clavicles follow the arms - the rig's rhythm: the shoulder moved, solved again from there)
    Pose sw = sp1;
    sw.setRotation(UpperarmR, aR.upper);
    sw.setRotation(ForearmR, aR.fore);
    sw.setRotation(HandR, aR.hand);
    if (aL) {
        sw.setRotation(UpperarmL, aL->upper);
        sw.setRotation(ForearmL, aL->fore);
        sw.setRotation(HandL, aL->hand);
    }
    r = solve(body, sw, inp.solve);
    aR = holdArm(body, K, r, Side::Right, G, d, n, hA, pd.grip, poleR, {aR.phi, aR.sig}, 4);
    if (aL) {
        aL = holdArm(body, K, r, Side::Left, GL, d, n * -1.0, hA, gL, poleL, {aL->phi, aL->sig}, 4);
    }
    st.prev.R = SwingArmAngles{aR.phi, aR.sig};
    st.prev.L = aL ? std::optional(SwingArmAngles{aL->phi, aL->sig}) : std::nullopt;
    st.prev.G = G - C;
    st.prev.d = d;
    // the free left hand (a weak swing's): its wrist toward the key's place, the forearm and the hand as the
    // base has them
    struct FreeArm {
        Quat upper, fore, hand;
    };
    std::optional<FreeArm> fL;
    if (st.tw < 0.999) {
        // On an overhead strike the straight interpolation takes the free wrist through
        // its shoulder. Route it in front of the shoulder until it clears the elbow's
        // folded range. This also keeps the bend plane on the same side of the pole.
        Vec3 T = C + M({Qc.fx, Qc.fy, Qc.fz}) * S;
        const Vec3 arm = math::rotate(math::conjugate(Rh), T - r.bones[UpperarmL].start) * (1 / S);
        const double overhead = math::smoothstep(st.frame / 28);
        const double folded = math::smoothstep((48 + arm.y) / 32);
        T = T + M({overhead * folded * std::max(0.0, 18 - arm.x), 0, 0}) * S;
        const Vec3 guide = poleL + M({-0.8, 0.3, 0.15}) * overhead;
        const rig::LimbRotations ik = rig::twoBone(skeleton, r, UpperarmL, ForearmL, T, guide, -1);
        const double tw0 = par(base, ForearmL).z;
        const Quat qF =
            ik.lower * math::axisAngle({0, 1, 0}, body.bone(ForearmL).dof->t.sign * tw0 * swingDegToRad);
        fL = FreeArm{ik.upper, qF, rig::paramsToQuat(body.bone(HandL), par(base, HandL))};
    }
    // the arms blended in by w, the left between free and on the handle by the two-hand share
    const auto blendP = [&](Bone id, Quat qa, Quat qb, double t) {
        const Vec3 pa = rig::clampParams(body.bone(id), rig::quatToParams(body.bone(id), qa));
        const Vec3 pb = rig::clampParams(body.bone(id), rig::quatToParams(body.bone(id), qb));
        return Vec3{pa.x + (pb.x - pa.x) * t, pa.y + (pb.y - pa.y) * t, pa.z + (pb.z - pa.z) * t};
    };
    const auto toward = [&](Bone id, Vec3 ps) {
        const Vec3 pb = rig::clampParams(body.bone(id), par(base, id));
        sp.joints[static_cast<std::size_t>(id)] = {pb.x + (ps.x - pb.x) * w, pb.y + (ps.y - pb.y) * w,
                                                   pb.z + (ps.z - pb.z) * w};
        sp.clearRotation(id);
    };
    const auto clamped = [&](Bone id, Quat q) {
        return rig::clampParams(body.bone(id), rig::quatToParams(body.bone(id), q));
    };
    toward(UpperarmR, clamped(UpperarmR, aR.upper));
    toward(ForearmR, clamped(ForearmR, aR.fore));
    toward(HandR, clamped(HandR, aR.hand));
    toward(UpperarmL, aL && fL ? blendP(UpperarmL, fL->upper, aL->upper, st.tw)
                               : clamped(UpperarmL, aL ? aL->upper : fL->upper));
    toward(ForearmL, aL && fL ? blendP(ForearmL, fL->fore, aL->fore, st.tw)
                              : clamped(ForearmL, aL ? aL->fore : fL->fore));
    toward(HandL,
           aL && fL ? blendP(HandL, fL->hand, aL->hand, st.tw) : clamped(HandL, aL ? aL->hand : fL->hand));
    Pose out = sp;
    // the grip back from a sprint's turn in the fingers and into the finger grip as the swing comes in; the
    // left fingers round the handle
    out.attachmentDirection[static_cast<std::size_t>(held)] =
        turnedAxis(pd, tuning.gait.batLow.regrip * (inp.gripK * (1 - w)) + K.grip * w);
    const double curlR = base.curl[0] ? *base.curl[0] : 1;
    const double curlL = base.curl[1] ? *base.curl[1] : 1;
    out.curl[0] = curlR;
    out.curl[1] = curlL + (K.curl - curlL) * st.tw * w;
    st.drawn = SwingDrawn{G, d, C, aR.excess, aL ? std::optional(aL->excess) : std::nullopt, P};
    st.bodyFrame = SwingFrame{centre, Rh, S, standK, {}};
    return out;
}

} // namespace prkos::biped
