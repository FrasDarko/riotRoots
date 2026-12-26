// The climb's arms: the hands' steps (the right hand's knob stabbed into the slope like a dagger, an empty
// left hand's palm laid on it), the right arm to the knob, the left arm carried for balance, the arms' rate
// limit and what the hands hold kept out of the slope and off the face.
#include "follow.hpp"
#include "prkos/motion/biped/bat.hpp"
#include "propClear.hpp"
#include "slopeInternal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace prkos::biped::detail {

using math::Quat;
using math::smoothstep;
using math::Vec3;

namespace {

constexpr double d2r = degToRad;
constexpr double twoPi = 2 * std::numbers::pi;
constexpr double infinity = std::numeric_limits<double>::infinity();

} // namespace

Quat blendJoint(const rig::Bone& bone, Quat a, Quat b, double t) {
    const rig::JointParams pa = rig::clampParams(bone, rig::quatToParams(bone, a));
    const rig::JointParams pb = rig::clampParams(bone, rig::quatToParams(bone, b));
    return rig::paramsToQuat(bone,
                             {pa.x + (pb.x - pa.x) * t, pa.y + (pb.y - pa.y) * t, pa.z + (pb.z - pa.z) * t});
}

Vec3 withinReach(Vec3 root, Vec3 target, double length, double lo, double hi,
                 const std::array<double, 2>* nearest) {
    const Vec3 d = target - root;
    const double l = math::length(d);
    const double a = lo * length;
    const double b = hi * length;
    if (nearest && l < ((*nearest)[0] + (*nearest)[1]) * length && l > 1e-9) {
        const double f = (*nearest)[0] * length;
        const double w = (*nearest)[1] * length;
        return math::madd(root, d, (f + w * std::exp((l - f - w) / w)) / l);
    }
    return l <= a ? target : math::madd(root, d, (b - (b - a) * std::exp(-(l - a) / (b - a))) / l);
}

// ------------------------------------------------------------------------------------------ the hands' steps

// THE HANDS' STEPS, the knob's and the palm's: a hand holds the slope (stance) or moves to its next hold. The
// hold within reach: the wrist no more than handReach of the arm's length from the shoulder - pulled back
// toward the shoulder 2 cm at a time until it is, with the shoulder where it will be at the touchdown, moved
// on with the body. It leaves the slope as the shoulder goes out of its reach - before the arm would drag it,
// as the feet - and as the stab ends.
void SlopeFrame::handSteps(SlopeHand& Hd, double pH, Vec3 sh0, double outS, FunctionRef<Vec3(Vec3)> wristOf,
                           double armLen) {
    const bool wrapH = Hd.phase && pH < *Hd.phase - 0.5;
    Hd.phase = pH;
    const auto handTarget = [&](double pNow) {
        const double dRem = aheadOf(phi, 1 - pNow) * Lc * mv;
        const double xf = x + side * dRem * std::cos(aP * d2r) * S;
        const double af = std::max(0.0, angleAt(xf));
        const Vec3 Bf{xf, smoothed(xf), 0};
        const double sA = math::dot(sh0 - B, tU) / S;
        const Vec3 Sp = sh0 + (Bf - B);
        const auto at = [&](double a) {
            const double xt = xf + side * a * std::cos(af * d2r) * S;
            const std::optional<double> g = surfaceAt(xt);
            return Vec3{xt, g ? *g : Bf.y - a * std::sin(af * d2r) * S, sh0.z + outS * C.handOut * S};
        };
        double a = sA + C.hand + Dst / 2;
        Vec3 K = at(a);
        std::optional<std::pair<double, Vec3>> best;
        for (int k = 0; k < 40; k++) {
            const double d = math::length(wristOf(K) - Sp);
            if (!best || d < best->first) {
                best = {d, K};
            }
            if (d <= C.handReach * armLen) {
                best = {d, K};
                break;
            }
            a -= 2;
            K = at(a);
        }
        return best->second;
    };
    const auto overReach = [&](Vec3 K, double f) { return math::length(wristOf(K) - sh0) > f * armLen; };
    if (Hd.stance) {
        if ((((pH >= duty && !wrapH) || overReach(Hd.contact, 0.96)) && mv > 0.01) || !*st.stabOn) {
            Hd.stance = false;
            Hd.liftPhase = pH;
            Hd.u = 0;
            Hd.wrapped = false;
            Hd.from = Hd.contact;
        }
    } else if (wrapH) {
        Hd.wrapped = true;
    }
    if (Hd.stance) {
        return;
    }
    if (!Hd.liftPhase) {
        Hd.liftPhase = pH;
        Hd.u = 0;
        Hd.wrapped = false;
    }
    const double uP =
        std::min(1.0, ((Hd.wrapped ? pH + 1 : pH) - *Hd.liftPhase) / std::max(1e-6, 1 - *Hd.liftPhase));
    Hd.u = std::min(1.0, std::max(Hd.u + (1 - mv) * dt / C.swingT, uP));
    const Vec3 tg = handTarget(Hd.wrapped ? 1 : pH);
    if (!Hd.aim || !(dt > 0)) {
        Hd.aim = SlopeHand::Aim{tg, {0, 0, 0}};
    } else {
        for (std::size_t i = 0; i < 3; i++) {
            followCritically(Hd.aim->p[i], Hd.aim->v[i], tg[i], C.aimW, dt);
        }
    }
    // (on its way: off the slope by the bell, and never in it - only at the end the knob digs in)
    Vec3 P =
        math::lerp(Hd.from, Hd.aim->p, math::minimumJerk(Hd.u)) + nU * (C.handLift * math::bell(Hd.u) * S);
    const std::optional<double> g = surfaceAt(P.x);
    if (g && P.y > *g) {
        P = {P.x, *g, P.z};
    }
    Hd.contact = P;
    if (Hd.u >= 1 && (Hd.wrapped || mv <= 0.01) && !overReach(P, C.handReach + 0.02) && kStab > 0.95) {
        Hd.stance = true;
        Hd.liftPhase.reset();
        Hd.aim.reset();
        Hd.contact = P;
    }
}

// ------------------------------------------------------------------------------------------------ the arms

// THE ARMS. On steep ground (kArm: from C.armOn[0] deg to [1]) the left arm carries what it holds out of the
// slope or, empty, holds out for balance (C.free); on the steepest (kStab: from C.stabOn[0] to [1]) the right
// hand stabs the bat's knob into the slope as a dagger - with the left foot, the diagonal of a crawl - and an
// empty left hand puts its palm on the slope with the right foot (the other diagonal); on gentle ground the
// arms swing (armsSwing). The knob's and the palm's moves as the feet's (handSteps).
void SlopeFrame::armsStage() {
    const rig::Skeleton& skeleton = body_.skeleton();
    const int bat = body_.attachment("bat");
    // (followed in time: over a slope's top the angle under the body falls from 45 to 0 deg in 0.06 s)
    const double kArmT = smoothstep((aP - C.armOn[0]) / (C.armOn[1] - C.armOn[0])) * (1 - runArms());
    if (!st.armShare || !(dt > 0)) {
        st.armShare = kArmT;
        st.armShareV = 0;
    } else {
        followCritically(*st.armShare, st.armShareV, kArmT, C.armW, dt);
    }
    kArm = std::max(0.0, std::min(1.0, *st.armShare));
    // (the stab - the right arm to the knob on the slope - only on ground of C.stabOn[1] deg or more, off
    // again below [0]: below, standing up on the slope, the knob does not reach it. On or off, followed in
    // time: blended part way the knob was off its hold, dragged 6-18 cm a plant. A body without the bat has
    // no knob to stab with: the prototype fails there, here the stab stays off.)
    if (!st.stabOn || !(dt > 0)) {
        st.stabOn = aP >= (C.stabOn[0] + C.stabOn[1]) / 2;
    } else if (aP >= C.stabOn[1]) {
        st.stabOn = true;
    } else if (aP <= C.stabOn[0]) {
        st.stabOn = false;
    }
    if (bat < 0 || (in.inBox && haste > 0.5)) {
        st.stabOn = false;
    }
    const double kStabT = *st.stabOn ? 1 : 0;
    if (!st.stabShare || !(dt > 0)) {
        st.stabShare = kStabT;
        st.stabShareV = 0;
    } else {
        followCritically(*st.stabShare, st.stabShareV, kStabT, C.armW, dt);
    }
    kStab = std::max(0.0, std::min(1.0, *st.stabShare));
    outR = r.bones[UpperarmR].start.z < r.bones[UpperarmL].start.z ? -1 : 1; // (the right shoulder's side, z)
    gd = bat >= 0 ? (gk > 0 ? batGrip(body_, tuning_, gk)
                            : skeleton.attachments()[static_cast<std::size_t>(bat)].spec.direction)
                  : Vec3{};

    {
        const rig::Bone& right = body_.bone(UpperarmR);
        const rig::Bone& rightFore = body_.bone(ForearmR);
        const rig::Bone& left = body_.bone(UpperarmL);
        const rig::Bone& leftFore = body_.bone(ForearmL);
        if (!st.knob) {
            SlopeHand fresh;
            fresh.from = bat >= 0 ? r.attachments[static_cast<std::size_t>(bat)].start : r.bones[HandR].end;
            st.knob = fresh;
        }
        SlopeHand& Hd = *st.knob;
        // (the knob's wrist: the knob dug in, + the fist's offset from it)
        const auto knobWrist = [&](Vec3 K) {
            return math::madd(K, nU, -C.stab.dig * S) + (st.stabOffset ? *st.stabOffset : nU * (10 * S));
        };
        handSteps(Hd, std::fmod(phi + 0.5 + C.handLead + 1, 1.0), r.bones[UpperarmR].start, outR, knobWrist,
                  (math::length(right.to) + math::length(rightFore.to)) * S);
        Hd.knob = Hd.contact;
        Hd.knobDug =
            math::madd(Hd.knob, nU, -C.stab.dig * smoothstep(Hd.stance ? 1 : (Hd.u - 0.8) / 0.2) * S);
        // (an empty left hand's palm: its wrist over it, down the slope from its middle - C.palm)
        palmFree = body_.held(Side::Left) == nullptr;
        const auto wristOfPalm = [&](Vec3 K) {
            return math::madd(K, nU, C.palm.up * S) + tU * (-C.palm.back * S);
        };
        if (palmFree) {
            if (!st.palm) {
                SlopeHand fresh;
                fresh.from = r.bones[HandL].end;
                st.palm = fresh;
            }
            handSteps(*st.palm, std::fmod(phi + C.handLead + 1, 1.0), r.bones[UpperarmL].start, -outR,
                      wristOfPalm, (math::length(left.to) + math::length(leftFore.to)) * S);
        }
        // the swing's arm bones as the joint parameters give them
        for (const Side sd : sides) {
            const std::array<Bone, 3> ids{sided(UpperarmR, sd), sided(ForearmR, sd), sided(HandR, sd)};
            for (std::size_t k = 0; k < 3; ++k) {
                qSw[index(sd) * 3 + k] = rig::clampQuat(
                    body_.bone(ids[k]), rig::paramsToQuat(body_.bone(ids[k]), pose.joints[ids[k]]));
            }
        }
        if (kArm > 0 || kStab > 0) {
            if (kStab > 0) {
                stabArm();
            } else {
                st.batAngles.reset();
                st.stabOffset.reset();
            }
            leftArm(wristOfPalm);
            armsRate();
        } else {
            st.armsActive = false;
            st.armRotations = {};
            st.batAngles.reset();
            st.stabOffset.reset();
            st.leftCarry.reset();
            st.palmAngles.reset();
        }
    }
}

// The right arm to the knob: the fist up the handle from it, the bat out of the slope along C.stab.dir (along
// it, out of it, sideways); the wrist's flexion and deviation and the forearm's twist by coordinate descent
// from the last frame's, within the joints' ranges and C.stab.rate deg/s.
void SlopeFrame::stabArm() {
    const rig::Skeleton& skeleton = body_.skeleton();
    const int bat = body_.attachment("bat");
    const rig::AttachmentSpec& batSpec = skeleton.attachments()[static_cast<std::size_t>(bat)].spec;
    const Vec3 knobT = st.knob->knobDug;
    const Vec3 stabD =
        math::normalized(Vec3{tU.x * C.stab.dir[0] + nU.x * C.stab.dir[1],
                              tU.y * C.stab.dir[0] + nU.y * C.stab.dir[1], outR * C.stab.dir[2]});
    const rig::Bone& hb = body_.bone(HandR);
    const rig::Bone& fbR = body_.bone(ForearmR);
    if (!st.stabOffset) {
        st.stabOffset = stabD * ((batSpec.gripAtCm + 6) * S);
    }
    ArmMemo memoR{st.rightElbow.turnOut, !st.knob->stance};
    const auto depthA = [&](Vec3 pt, double rad) {
        const std::optional<double> g = surfaceAt(pt.x);
        return g ? rad - (*g - pt.y) / S * std::cos(aP * d2r) : -infinity;
    };
    const rig::JointParams h0 = pose.joints[HandR];
    const rig::Dof& hd = *hb.dof;
    const rig::Dof& fd = *fbR.dof;
    const std::optional<WristAngles> a0 = st.batAngles;
    const double lim = a0 && dt > 0 ? C.stab.rate * dt : 180;
    std::optional<Quat> fqIK;
    const auto solveBat = [&] {
        const Solved ra = solve(body_, pose, fo);
        const Quat upperWorld = ra.bones[UpperarmR].rotation;
        if (pose.hasRotation(ForearmR)) {
            fqIK = pose.rotations[ForearmR];
        }
        const rig::JointParams f0 = rig::quatToParams(fbR, *fqIK);
        pose.clearRotation(ForearmR);
        const WristAngles ref = a0 ? *a0 : WristAngles{h0.x, h0.y, f0.z};
        const std::array<std::array<double, 2>, 3> box{
            {{std::max(hd.a.minDeg, ref.f - lim), std::min(hd.a.maxDeg, ref.f + lim)},
             {std::max(hd.b.minDeg, ref.d - lim), std::min(hd.b.maxDeg, ref.d + lim)},
             {std::max(fd.t.minDeg, ref.w - lim), std::min(fd.t.maxDeg, ref.w + lim)}}};
        const auto cost = [&](const std::array<double, 3>& a) {
            const Quat Rf = upperWorld * rig::clampQuat(fbR, rig::paramsToQuat(fbR, {f0.x, f0.y, a[2]}));
            const Quat Rh = Rf * rig::clampQuat(hb, rig::paramsToQuat(hb, {a[0], a[1], h0.z}));
            return 1 - math::dot(math::normalized(math::rotate(Rh, gd)), stabD) +
                   4e-6 * (std::pow(a[0] - ref.f, 2) + std::pow(a[1] - ref.d, 2) + std::pow(a[2] - ref.w, 2));
        };
        const WristAngles start = st.batAngles ? *st.batAngles : ref;
        std::array<double, 3> a{start.f, start.d, start.w};
        descend<3>(a, box, cost, descendSteps);
        st.batAngles = WristAngles{a[0], a[1], a[2]};
        pose.joints[HandR] = {a[0], a[1], h0.z};
        pose.joints[ForearmR] = {f0.x, f0.y, a[2]};
    };
    const double armLen =
        (math::length(body_.bone(UpperarmR).to) + math::length(body_.bone(ForearmR).to)) * S;
    const auto armR = [&] {
        // (within reach: the IK beyond it is unreliable - the knob then short of its place)
        const Vec3 shR = r.bones[UpperarmR].start;
        const Vec3 W0 = withinReach(shR, knobT + *st.stabOffset, armLen, 0.92, 0.98);
        Vec3 out = math::normalized(r.bones[UpperarmR].start - r.bones[Spine3].start);
        out.y = 0;
        const std::array<double, 2>& pl = C.stab.pole;
        armToWrist(
            body_, r, pose, fo, Side::Right, [&](const Solved&) { return W0; },
            [&](double k) { return tU * pl[0] + nU * pl[1] + math::normalized(out) * k; }, C.stab.elbowOut,
            DepthQuery(depthA), &memoR);
        return W0;
    };
    struct Best {
        double e = 0;
        Vec3 off{};
        Quat upper{};
        std::optional<Quat> fore{};
        rig::JointParams jh{};
        rig::JointParams jf{};
        WristAngles angles{};
        std::optional<double> turnOut{};
    };
    std::optional<Best> best;
    const int batIndex = bat;
    for (int it = 0; it < 5; it++) {
        armR();
        solveBat();
        const Solved ra = solve(body_, pose, fo);
        const double kErr = math::length(ra.attachments[static_cast<std::size_t>(batIndex)].start - knobT);
        if (!best || kErr < best->e) {
            best = Best{kErr,
                        ra.bones[ForearmR].end - ra.attachments[static_cast<std::size_t>(batIndex)].start,
                        pose.rotations[UpperarmR],
                        fqIK,
                        pose.joints[HandR],
                        pose.joints[ForearmR],
                        *st.batAngles,
                        memoR.k};
        }
        st.stabOffset = ra.bones[ForearmR].end - ra.attachments[static_cast<std::size_t>(batIndex)].start;
        if (kErr < 0.3 * S) {
            break;
        }
    }
    pose.setRotation(UpperarmR, best->upper);
    fqIK = best->fore;
    pose.joints[HandR] = best->jh;
    pose.joints[ForearmR] = best->jf;
    st.batAngles = best->angles;
    memoR.k = best->turnOut;
    st.stabOffset = best->off;
    pose.setRotation(ForearmR, rig::clampQuat(fbR, rig::paramsToQuat(fbR, pose.joints[ForearmR])));
    pose.setRotation(HandR, rig::clampQuat(hb, rig::paramsToQuat(hb, pose.joints[HandR])));
    st.rightElbow.turnOut = memoR.k;
    st.rightElbow.free = memoR.free;
}

// The left arm carries what it holds, or, empty, is held out for balance: its wrist's place from the shoulder
// - hanging, forward, out to her left; swinging with the right leg, out and up for balance, against the
// trunk's side bend; off the slope - followed by a spring (relative to the shoulder). An empty hand's palm on
// the slope on the steepest (kP: kStab), stepping. From the swinging arm by kArm in place - its wrist and its
// elbow's side -, then the IK: the two arms' rotations differ by up to 180 deg, and a blend of the rotations
// swung the arm out 45 cm to the side and over to the other. The forearm's twist stays the swing's - the
// palm's turns it to lay the palm on the slope.
void SlopeFrame::leftArm(FunctionRef<Vec3(Vec3)> wristOfPalm) {
    const rig::Skeleton& skeleton = body_.skeleton();
    // The table an arm holding something is read by: the prototype's `SLOPE.carry` is a number at run time
    // (the key is given twice in its table), so it fails there; the carry the table's first entry gives is
    // used.
    const Tuning::Slope::Free held{30, 18, 8, 10, 0.05, {16, 10}, 0.6, 14, {1, 0.5, 0.2}, 2.6, 0.55};
    const Tuning::Slope::Free& Cb = palmFree ? C.free : held;
    const double kP = palmFree ? kStab : 0;
    const Vec3 sh = r.bones[UpperarmL].start;
    const Vec3 fwd{side, 0, 0};
    const Vec3 down{0, 1, 0};
    const Vec3 outL{0, 0, -outR};
    const int nDown = (st.feetState[0].stance ? 1 : 0) + (st.feetState[1].stance ? 1 : 0) +
                      (st.knob && st.knob->stance && kStab > 0.5 ? 1 : 0) +
                      (kP > 0.5 && st.palm->stance ? 1 : 0);
    const double need = mv * std::max(0.0, 1 - nDown / 3.0);
    const double sw = Cb.swing * mv * std::cos(twoPi * (phi - Cb.lag));
    const std::array<double, 3> oT{Cb.down - Cb.bal[1] * need, Cb.fwd + sw,
                                   Cb.out + Cb.bal[0] * need + Cb.counter * st.latDeg};
    Vec3 Wt = math::madd(sh, down, oT[0] * S) + fwd * (oT[1] * S) + outL * (oT[2] * S);
    // (off the slope: along its normal, from the smoothed surface)
    const double gW = smoothed(Wt.x);
    const double above = (gW - Wt.y) / S * std::cos(aP * d2r);
    if (above < Cb.clear) {
        Wt = math::madd(Wt, nU, (Cb.clear - above) * S);
    }
    const double armL = (math::length(body_.bone(UpperarmL).to) + math::length(body_.bone(ForearmL).to)) * S;
    Vec3 off = Wt - sh;
    {
        const double l = math::length(off);
        if (l > 0.95 * armL) {
            off = off * (0.95 * armL / l);
        }
    }
    // (the spring: the offset from the shoulder, sub-stepped)
    if (!st.leftCarry || !(dt > 0)) {
        st.leftCarry = SlopeState::Carry{off, {0, 0, 0}};
    } else {
        SlopeState::Carry& cs = *st.leftCarry;
        const double w0 = twoPi * Cb.hz;
        const double n = std::max(1.0, std::ceil(dt / (1.0 / 240)));
        const double hh = dt / n;
        for (double i = 0; i < n; i++) {
            for (std::size_t k = 0; k < 3; k++) {
                cs.v[k] += (w0 * w0 * (off[k] - cs.x[k]) - 2 * Cb.zeta * w0 * cs.v[k]) * hh;
                cs.x[k] += cs.v[k] * hh;
            }
        }
    }
    const Vec3 Wc = sh + st.leftCarry->x;
    const Vec3 Wsw = r.bones[ForearmL].end;
    const Vec3 ax0 = math::normalized(math::lerp(Wsw, Wc, kArm) - sh);
    const Vec3 eo = r.bones[UpperarmL].end - sh;
    const Vec3 pSw = math::normalized(math::madd(eo, ax0, -math::dot(eo, ax0)));
    const Vec3 pC = math::normalized(down * Cb.pole[0] + outL * Cb.pole[1] + fwd * -Cb.pole[2]);
    Vec3 W = math::lerp(Wsw, Wc, kArm);
    const Vec3 pole = math::normalized(math::lerp(pSw, pC, kArm));
    const rig::Bone& fb = body_.bone(ForearmL);
    const rig::JointParams fs = pose.joints[ForearmL];
    Solved ra = r;
    std::array<double, 2> fp{0, 0};
    // (the forearm: the IK's bend - toward the swing's by kArm -, the swing's twist)
    const auto setFore = [&](Quat q) {
        const rig::JointParams p = rig::quatToParams(fb, q);
        fp = {p.x, fs.y + (p.y - fs.y) * kArm};
        pose.setRotation(ForearmL, rig::clampQuat(fb, rig::paramsToQuat(fb, {fp[0], fp[1], fs.z})));
    };
    if (kP > 0) {
        // (the palm's wrist, within reach and off the shoulder; its elbow back down the slope, a little out
        // of it and out to her side by C.palm.elbowOut - armToWrist, as the knob's arm; a ladder of
        // turn-outs, switched between them as the palm swung past the shoulder, the arm lagging at the
        // joints' rate)
        W = math::lerp(
            W, withinReach(sh, wristOfPalm(st.palm->contact), armL, 0.92, 0.98, &C.palm.minReachShare), kP);
        const std::array<double, 2>& pp = C.palm.pole;
        const Vec3 oN =
            math::normalized(Vec3{sh.x - r.bones[Spine3].start.x, 0, sh.z - r.bones[Spine3].start.z});
        const auto depthL = [&](Vec3 pt, double rad) {
            const std::optional<double> g = surfaceAt(pt.x);
            return g ? rad - (*g - pt.y) / S * std::cos(aP * d2r) : -infinity;
        };
        if (!st.leftElbow) {
            st.leftElbow = SlopeElbow{};
        }
        SlopeElbow& memoL = *st.leftElbow;
        memoL.free = !st.palm->stance;
        // (and toward where the elbow was, from the shoulder, C.palm.keep: the palm swinging from behind the
        // shoulder up past it, the shoulder-wrist line swept through the pole and the elbow's plane flipped)
        const Vec3 ax = math::normalized(W - sh);
        const std::optional<Vec3> eP = memoL.direction;
        const std::optional<Vec3> pPrev =
            eP ? std::optional<Vec3>(math::madd(*eP, ax, -math::dot(*eP, ax))) : std::nullopt;
        const double lp = pPrev ? math::length(*pPrev) : 0;
        const Vec3 keepP = lp > 1e-6 ? *pPrev * (C.palm.keep * kP / lp) : Vec3{0, 0, 0};
        ArmMemo memo{memoL.turnOut, memoL.free};
        armToWrist(
            body_, r, pose, fo, Side::Left, [&](const Solved&) { return W; },
            [&](double k) {
                return math::normalized(math::lerp(pole, tU * pp[0] + nU * pp[1] + oN * k, kP) + keepP);
            },
            C.palm.elbowOut, DepthQuery(depthL), &memo);
        memoL.turnOut = memo.k;
        memoL.free = memo.free;
        setFore(pose.rotations[ForearmL]);
        ra = solve(body_, pose, fo);
        memoL.direction = ra.bones[UpperarmL].end - ra.bones[UpperarmL].start;
    } else {
        for (int it = 0; it < 2; it++) {
            const rig::LimbRotations ika = rig::twoBone(skeleton, ra, UpperarmL, ForearmL, W, pole, -1);
            pose.setRotation(UpperarmL, ika.upper);
            setFore(ika.lower);
            ra = solve(body_, pose, fo);
        }
        if (st.leftElbow) {
            st.leftElbow->direction = ra.bones[UpperarmL].end - ra.bones[UpperarmL].start;
        }
    }
    pose.setRotation(HandL, qSw[3 + 2]);
    // (the palm laid on the slope: the fingers up it - the hand's -y along tU -, the palm - its +z, the left
    // hand's palmar side - into it; the wrist's flexion and deviation and the forearm's twist by descent,
    // within the joints' ranges and C.palm.rate deg/s; blended in by kP. The fingers flat on the slope while
    // it stands - curl, in and out across its swing's start and end)
    if (kP > 0) {
        const rig::Bone& hb = body_.bone(HandL);
        const rig::JointParams h0 = pose.joints[HandL];
        const WristAngles a = layPalm(body_, Side::Left, ra.bones[UpperarmL].rotation, fp, h0.z, tU, nU * -1,
                                      st.palmAngles ? *st.palmAngles : WristAngles{h0.x, h0.y, fs.z},
                                      st.palmAngles && dt > 0 ? C.palm.rate * dt : 180);
        st.palmAngles = a;
        pose.setRotation(ForearmL,
                         rig::clampQuat(fb, rig::paramsToQuat(fb, {fp[0], fp[1], fs.z + (a.w - fs.z) * kP})));
        pose.setRotation(HandL, blendJoint(hb, qSw[3 + 2],
                                           rig::clampQuat(hb, rig::paramsToQuat(hb, {a.f, a.d, h0.z})), kP));
        const SlopeHand& Hp = *st.palm;
        const double flat = Hp.stance ? 1
                                      : std::max(1 - smoothstep(Hp.u / (1 - C.palm.curlU)),
                                                 smoothstep((Hp.u - C.palm.curlU) / (1 - C.palm.curlU)));
        pose.curl[index(Side::Left)] = 1 - (1 - C.palm.curl) * kP * flat * kE;
    } else {
        st.palmAngles.reset();
    }
}

// The bones turn at most C.armRate deg/s - the elbow's turn-out changes in steps; slowed, the wrist is put
// back by the IK with the elbow's plane through where it went - and are blended from the swinging arms by
// kStab.
void SlopeFrame::armsRate() {
    st.armsActive = true;
    for (const Side sd : sides) {
        const std::array<Bone, 3> ids{sided(UpperarmR, sd), sided(ForearmR, sd), sided(HandR, sd)};
        for (std::size_t k = 0; k < 3; ++k) {
            const Bone id = ids[k];
            const std::size_t n = index(sd) * 3 + k;
            const std::optional<Quat> q0 = st.armRotations[n];
            // (the right arm swinging - no stab: its swing, kept for the stab's start)
            if (sd == Side::Right && !(kStab > 0)) {
                st.armRotations[n] = qSw[n];
                continue;
            }
            Quat q1 = pose.rotations[static_cast<std::size_t>(id)];
            if (q0 && dt > 0) {
                const double dd =
                    std::min(1.0, std::abs(q0->x * q1.x + q0->y * q1.y + q0->z * q1.z + q0->w * q1.w));
                const double an = 2 * std::acos(dd) / d2r;
                const double lm = lerpTable(C.armRate, v) * dt;
                if (an > lm) {
                    q1 = math::slerp(*q0, q1, lm / an);
                }
            }
            st.armRotations[n] = q1;
            // (in the joints' angles, blendJ: the left upper arm turns ~180 deg from its swing to its carry,
            // and the shortest way flipped sides half way - the hand 70 cm in one frame; the left arm blended
            // in place already, above)
            pose.setRotation(id, sd == Side::Left ? q1 : blendJoint(body_.bone(id), qSw[n], q1, kStab));
        }
    }
    if (kStab > 0) {
        pose.joints[ForearmR] = {};
        pose.joints[HandR] = {};
    }
}

// What the hands hold, kept out of the slope and off the face.
void SlopeFrame::props() {
    const rig::Skeleton& skeleton = body_.skeleton();
    const math::ObliqueProjection pj = in.projection ? *in.projection : math::ObliqueProjection{0, 0.4, 0};
    const auto project = [&](Vec3 q) { return math::Vec2{q.x + pj.shearX * q.z, q.y - pj.shearY * q.z}; };
    const math::Vec2 head = project(r.points[HeadCentre]);
    const auto penAt = [&](Vec3 c, double rad) {
        const math::Vec2 q = project(c);
        const std::optional<double> g = surfaceAt(c.x);
        return std::max(g ? rad * S - (*g - c.y) * std::cos(aP * d2r) : -infinity,
                        (11 + rad) * S - std::hypot(q.x - head.x, q.y - head.y));
    };
    for (std::size_t k = 0; k < skeleton.attachments().size(); ++k) {
        // (the bat only while the hand does not hold it on the slope - placed by its knob there: faded out
        // from kStab 0.3 to 0.7; switched off at 0.5 the fist jumped 12 cm)
        const double wC =
            skeleton.attachments()[k].spec.name == "bat" ? 1 - smoothstep((kStab - 0.3) / 0.4) : 1;
        if (wC <= 0) {
            continue;
        }
        const int hid = skeleton.attachments()[k].bone;
        const int fid = skeleton.bone(hid).parent;
        const auto qOf = [&](int id) {
            return pose.hasRotation(id)
                       ? pose.rotations[static_cast<std::size_t>(id)]
                       : rig::clampQuat(
                             skeleton.bone(id),
                             rig::paramsToQuat(skeleton.bone(id), pose.joints[static_cast<std::size_t>(id)]));
        };
        const std::array<int, 2> ids{fid, hid};
        const std::array<Quat, 2> q0{qOf(fid), qOf(hid)};
        for (const int id : ids) {
            if (pose.hasRotation(id)) {
                pose.joints[static_cast<std::size_t>(id)] =
                    rig::quatToParams(skeleton.bone(id), pose.rotations[static_cast<std::size_t>(id)]);
                pose.clearRotation(id);
            }
        }
        propClear(body_, tuning_, r, pose, std::nullopt, 0, static_cast<int>(k), st.propKept[k],
                  st.seconds > dt ? dt : 1, PenetrationQuery(penAt), true);
        if (wC < 1) {
            for (std::size_t n = 0; n < 2; ++n) {
                pose.setRotation(ids[n], math::slerp(q0[n], qOf(ids[n]), wC));
                pose.joints[static_cast<std::size_t>(ids[n])] = {};
            }
        }
    }
}

// ----------------------------------------------------------------------------------------------- the end

SlopeResult SlopeFrame::finish() {
    // the arms from the last pose's, in the joints' angles, blendJ: the arm's rotations can be ~180 deg apart
    if (kE < 1) {
        for (std::size_t n = 6; n < tuning_.slopeIds.size(); ++n) {
            const Bone id = tuning_.slopeIds[n];
            const Quat qa = st.from->rotation[n];
            const Quat qb =
                pose.hasRotation(id)
                    ? pose.rotations[static_cast<std::size_t>(id)]
                    : rig::clampQuat(
                          body_.bone(id),
                          rig::paramsToQuat(body_.bone(id), pose.joints[static_cast<std::size_t>(id)]));
            pose.setRotation(id, blendJoint(body_.bone(id), qa, qb, kE));
        }
    }
    r = solve(body_, pose, fo);
    props();
    r = solve(body_, pose, fo);
    st.feet = {r.bones[ShankR].end, r.bones[ShankL].end};
    st.params = SlopeParams{ang, v, phi, duty, Lc, kA, h, st.lift, kE, st.room};

    SlopeResult result;
    result.pose = pose;
    result.climbShare = kA;
    result.groundAngleDeg = aP;
    if (st.room) {
        result.legRoomCm = st.room->hi - st.room->lo;
    }
    result.ankles = st.feet;
    return result;
}

} // namespace prkos::biped::detail
