// Batting over a moving pose. The arms solve for the planned strike, while a standing
// batter loads on her rear foot, steps into the pitch and pivots through the finish.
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

// Exaggerate the gather and the wrap on either side of the hitting arc. The arc itself
// belongs to swingPlanBat, including the velocity at both ends.
SwingQuantities baseballSwing(const SwingTuning& tuning, const SwingState& st, double style,
                              double standing) {
    // At release use the strike's equivalent, unwrapped angles even before
    // the first time step. A buffered swing can start on the next turn.
    SwingQuantities q = st.phase == SwingPhase::Strike && st.t == 0 ? st.strike.L : *st.Q;
    if (st.runningStrike && st.returnSeconds > 0 && st.phase == SwingPhase::Strike && st.t < st.strike.D) {
        q = lerpQuantities(st.Q0, st.strike.L, math::smoothstep(st.k + st.t / st.returnSeconds));
    }
    const double angle = q.b - st.contactB;
    // A buffered wind can approach the load by continuing past the finish
    // through +180 degrees. Its wrapped angle represents the same load.
    const double reload =
        st.returnSeconds == 0 && st.phase == SwingPhase::Wind && angle > 20 ? math::smoothstep(st.k) : 0;
    const double load = style * math::smoothstep((tuning.active[0] - angle + 360 * reload) / 54);
    const double wrap = style * math::smoothstep((angle - tuning.active[1]) / 48) * (1 - reload);
    const double level = 1 - math::smoothstep(std::abs(st.frame - tuning.aim.fwd) / 55);
    const double oneHand = 1 - math::smoothstep(st.c / std::max(.01, tuning.two[0]));

    // Sit over the rear leg, then drive the hips through before the shoulders.
    q.sh += 9 * (wrap - load);
    q.dr += 10 * load + 6 * wrap;
    q.pel += 12 * (wrap - oneHand * load);
    q.ch += 21 * (wrap - oneHand * load);
    q.fl += 6 * oneHand * load - 8 * wrap;

    // Show the barrel over the rear shoulder, lag the wrists behind the handle on
    // the way down and finish with the barrel reaching back over the lead shoulder.
    const double drop = math::smoothstep((q.a + 67) / 52);
    const double turn = math::smoothstep((q.e + 36) / 28);
    q.b += level * ((52 + 46 * turn) * wrap - 12 * oneHand * load);
    q.eb += level * ((14 * oneHand - 32 * drop * st.tw) * load - (24 + 47 * turn) * wrap);

    // The wrists tip the barrel twice to each rock of the hips. Carry the phase
    // through release, then coil back against the stride before the hands lead.
    const double forwardGrip = math::smoothstep(-tuning.extensionGrip / 35);
    const double ready =
        standing * level * load * (.25 + .75 * forwardGrip) * math::smoothstep((st.c - .38) / .48);
    if (ready > 0) {
        const double t = st.windSeconds + st.t;
        const double beat = 5.2 * t;
        const double rock = std::sin(beat);
        const double waggle = std::sin(2 * beat + .42 * rock);
        const double approach = st.phase == SwingPhase::Strike ? (st.t - st.strike.D) / st.strike.Tc : 0;
        const double coil = math::hump(approach, .28, .58);
        const double idle = 1 - math::smoothstep(approach / .36);
        const double pull = ready * (1 - math::smoothstep((approach - .14) / .32));
        q.sh -= ready * (5 + 2.8 * rock * idle + 7 * coil);
        q.dr += ready * (3 + 2.3 * std::cos(beat) * idle + 4 * coil);
        q.pel -= pull * (8 + 4 * rock * idle);
        q.ch -= pull * (20 + 7 * rock * idle + 10 * coil);
        q.fl -= pull * (13 + 3 * rock * idle);
        q.a -= pull * (12 + 6 * std::cos(beat) * idle + 13 * coil);
        q.e += pull * (26 + 5 * rock * idle + 6 * coil);
        q.b -= pull * (18 + 10 * rock * idle + 22 * coil);
        q.eb += pull * (31 * waggle * idle - 8 - 28 * coil);
    }
    return q;
}

} // namespace

Pose swingPose(const Body& body, const Tuning& tuning, const SwingTuning& K, SwingState& st, const Pose& gait,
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
        st.stride = 0;
        st.drawn.reset();
        if (inp.wantFrame) {
            const Solved rb = solve(body, gait, inp.solve);
            st.bodyFrame = SwingFrame{math::lerp(rb.bones[UpperarmR].start, rb.bones[UpperarmL].start, 0.5),
                                      rb.worldRotation,
                                      S,
                                      (1 - *st.airK) * (1 - *st.movK),
                                      {}};
        } else {
            st.bodyFrame.reset();
        }
        return gait;
    }
    const double w = st.w;
    const double level = std::clamp(inp.styleLevel, 0.0, 1.0);
    // Give the default style most of the stride. Limit the extreme to the reach
    // of both wrists during the late turn of the barrel.
    const double style = .74 * level * (2 - level);
    const SwingPlane P = swingPlane(K, st.frame);
    const double airK = *st.airK;
    // A stop after release must not start a standing stride halfway through
    // the hit. Leave the feet to the stopping gait until the swing fades.
    const double standK = st.runningStrike ? 0 : (1 - airK) * (1 - *st.movK);
    const SwingQuantities Qc = baseballSwing(K, st, style, standK);
    // A sprinter's counter-rotating shoulders can pull the supporting hand
    // out of reach. Carry the running feet under a steady batting torso.
    const double brace = math::smoothstep(-K.extensionGrip / 35) * (1 - standK) * math::smoothstep(2 * w);
    Pose base = gait;
    if (brace > 1e-4) {
        const auto stand = namedPose("stand");
        for (const Bone id : {Pelvis, Spine1, Spine2, Spine3, Neck, Head}) {
            const Quat from =
                gait.hasRotation(id) ? gait.rotations[id] : rig::paramsToQuat(body.bone(id), gait.joints[id]);
            base.setRotation(id, math::slerp(from, rig::paramsToQuat(body.bone(id), stand[id]), brace));
        }
        base.spin *= 1 - brace;
        base.tilt *= 1 - brace;
    }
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
    const double stance = standK * style;
    const double power = math::smoothstep(st.c / .85);
    // The wind-up lives above two planted boots. Time the entire step to the
    // approach, after any wait for the pitch, without delaying contact.
    double gather = 0;
    if (st.phase == SwingPhase::Wind) {
        st.stride = std::max(0.0, st.stride - dt / std::max(.01, K.coil));
    } else if (st.phase == SwingPhase::Strike) {
        const double step = (st.t - st.strike.D) / (.80 * st.strike.Tc);
        gather = math::hump(step, .43, .57) * (.44 + .56 * power);
        st.stride = math::smoothstep((step - .15) / .85);
    }
    const double drive = st.stride;
    // A wide forward swing needs extra bend at the knees. Lower the hips,
    // keeping the hands on their planned path and the high reach of overhead hits.
    const double forwardSwing = 1 - math::smoothstep(std::abs(st.frame - K.aim.fwd) / 45);
    const double sink = forwardSwing * stance * (3 + 9 * power) * math::smoothstep((drive - .75) * 4);
    const double turn = Qc.pel - forwardSwing * stance * .95 * std::max(0., Qc.pel - 34);
    // A sprinter has to get each knee past the hips. Share more of the wind and
    // finish with the spine instead of twisting the hips out of the stride.
    const double dP = math::lerp(turn, std::clamp(turn, -16., 33.), brace);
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
        o.root.y += S * sink * k;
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
    // Lift the lead knee first, then reach and plant before the turn on the rear toe.
    // Running and airborne feet keep their own targets.
    if (airK < 1) {
        Solved moving;
        if (brace > 1e-4) {
            moving = solve(body, gait, inp.solve);
        }
        const Solved& feet = brace > 1e-4 ? moving : rb;
        const Solved r1 = solve(body, sp, inp.solve);
        const double pivot =
            math::smoothstep((Qc.b - st.contactB - K.active[0]) / std::max(1.0, K.active[1] - K.active[0]));
        const double stride = math::smoothstep(w);
        // Set the rear foot, then open the lead foot. Once set, the stance
        // width is independent of charge. Reverse the transfer on recovery.
        const bool returning = st.phase == SwingPhase::Off;
        const double enter = (st.windSeconds + st.t) / .145;
        const double backStep = returning ? std::min(enter, 2 * st.z - 1) : enter;
        const double frontStep = returning ? std::min(enter - 1, 2 * st.z) : enter - 1;
        const double back = math::minimumJerk(backStep);
        const double front = math::minimumJerk(frontStep);
        const double backLift = (returning ? 13 : 3.8) * math::bell(backStep);
        const double frontLift = (returning ? 16 : 3.6) * math::bell(frontStep);
        for (const Side s : sides) {
            const Bone thigh = sided(ThighR, s);
            const Bone shank = sided(ShankR, s);
            const Bone foot = sided(FootR, s);
            Vec3 A = feet.bones[static_cast<std::size_t>(shank)].end;
            Quat footTurn = feet.bones[static_cast<std::size_t>(foot)].rotation;
            if (s == Side::Left) {
                const double set = (20 + 14 * forwardSwing) * front;
                const double reach = 24 + 8 * power + 28 * forwardSwing;
                const double step = math::lerp(set, returning ? front * reach : reach, drive);
                A = A + M({step, 56 * gather * stride + frontLift, 0}) * (S * stance);
                footTurn = footTurn * math::rotZ(-17 * gather * stride * stance * swingDegToRad);
            } else {
                const Vec3 toe = feet.points[TipR];
                const Quat roll = math::rotZ(-40 * pivot * drive * stride * stance * swingDegToRad);
                const Quat turned = footTurn * roll;
                A = toe + math::rotate(turned * math::conjugate(footTurn), A - toe) +
                    M({-(27 + 6 * forwardSwing) * back, backLift, 0}) * (S * stance);
                footTurn = turned;
            }
            const Vec3 H = feet.bones[static_cast<std::size_t>(thigh)].start;
            const Vec3 Kn = feet.bones[static_cast<std::size_t>(thigh)].end;
            const Vec3 ax = math::normalized(A - H);
            const Vec3 kv = Kn - H;
            const Vec3 pv = kv - ax * math::dot(kv, ax);
            const Vec3 forward = M({1, 0, 0});
            const Vec3 bend = math::length(pv) > 1e-6 ? math::normalized(pv) : forward;
            // A knee carried from the base can be behind the new hip-ankle line.
            const Vec3 knee = M({1, 0, s == Side::Right ? .35 - .2 * pivot : .55 * gather});
            const double plantedLeg = s == Side::Left ? front : back;
            // A nearly straight base leg can put the knee behind the ankle
            // during the last step back. Keep the bend on the forward side.
            const auto rest = returning && stance > 0 && math::dot(bend, forward) < 0 ? forward : bend;
            const Vec3 pole =
                math::lerp(rest, knee, math::smoothstep(stance * std::max(stride, plantedLeg) * 4));
            auto ik = rig::twoBone(skeleton, r1, thigh, shank, A, pole, 1);
            if (s == Side::Right && (stance > 0 || brace > 0) && inp.solve.limits) {
                // A bent knee can demand more ankle flexion than the boot allows.
                // Lift the ankle by the toe's resulting penetration and solve again.
                const Quat lower = r1.bones[Pelvis].rotation * ik.upper * ik.lower;
                const Quat local = math::conjugate(lower) * footTurn;
                const Vec3 tip = math::rotate(math::conjugate(feet.bones[foot].rotation),
                                              feet.points[TipR] - feet.bones[shank].end);
                const Vec3 miss = math::rotate(lower * rig::clampQuat(body.bone(foot), local), tip) -
                                  math::rotate(footTurn, tip);
                const double planted = math::smoothstep(stance * back * 3);
                const Vec3 correction{miss.x * planted,
                                      std::max(0., miss.y) *
                                          math::smoothstep(std::max(stance, brace) * stride * 3),
                                      miss.z * planted};
                if (math::length(correction) > .01 * S) {
                    A = A - correction;
                    ik = rig::twoBone(skeleton, r1, thigh, shank, A, pole, 1);
                }
            }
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
    // A long forward reach needs the handle turned further in the fingers.
    // Guide the rear elbow out as the arms extend through contact.
    const double grip = K.grip + K.extensionGrip * forwardSwing;
    const Vec3 hA = turnedAxis(pd, grip);
    const SwingArmMemory pr = st.prev;
    const double reach =
        math::smoothstep(-K.extensionGrip / 35) * forwardSwing * math::smoothstep((Qc.r - 47) / 11);
    const Vec3 poleR = M({-0.3, -1 + 1.65 * reach, 0.6 + .5 * reach});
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
        turnedAxis(pd, tuning.gait.batLow.regrip * (inp.gripK * (1 - w)) + grip * w);
    const double curlR = base.curl[0] ? *base.curl[0] : 1;
    const double curlL = base.curl[1] ? *base.curl[1] : 1;
    out.curl[0] = curlR;
    out.curl[1] = curlL + (K.curl - curlL) * st.tw * w;
    st.drawn = SwingDrawn{G, d, C, aR.excess, aL ? std::optional(aL->excess) : std::nullopt, P};
    st.bodyFrame = SwingFrame{centre, Rh, S, standK, {}};
    return out;
}

} // namespace prkos::biped
