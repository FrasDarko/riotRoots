// The climb's legs: where a planted foot can be (the leg's room), the footholds, the swing's path, each leg
// solved to its shoe tip, and the pelvis held up by the legs that hold it.
#include "follow.hpp"
#include "slopeInternal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace prkos::biped::detail {

using math::Quat;
using math::smoothstep;
using math::Vec3;

namespace {

constexpr double d2r = degToRad;
constexpr double infinity = std::numeric_limits<double>::infinity();

/// How far a joint's swing is past its ellipse (rig clampParams): > 1 out, the forward kinematics scales it
/// back.
double ellOut(const rig::Bone& bone, Quat q) {
    const rig::Dof& d = *bone.dof;
    const rig::JointParams p = rig::quatToParams(bone, q);
    const double A = p.x > 0 ? d.a.maxDeg : -d.a.minDeg;
    const double B = p.y > 0 ? d.b.maxDeg : -d.b.minDeg;
    return (A > 0 ? std::pow(p.x / A, 2) : 0) + (B > 0 ? std::pow(p.y / B, 2) : 0);
}

/// A joint's angles brought into its range softly: within w deg of a limit they approach it exponentially
/// (slope 1 where that starts), never past it.
rig::JointParams softJoint(const rig::Dof& dof, rig::JointParams p) {
    const std::array<std::array<double, 2>, 3> lim{
        {{dof.a.minDeg, dof.a.maxDeg}, {dof.b.minDeg, dof.b.maxDeg}, {dof.t.minDeg, dof.t.maxDeg}}};
    rig::JointParams out = p;
    for (std::size_t i = 0; i < 3; ++i) {
        const double v = p[i];
        const double lo = lim[i][0];
        const double hi = lim[i][1];
        if (hi - lo < 1e-6) {
            out[i] = lo;
            continue;
        }
        const double w = std::min(8.0, (hi - lo) / 4);
        out[i] = v > hi - w   ? hi - w * std::exp(-(v - (hi - w)) / w)
                 : v < lo + w ? lo + w * std::exp(-(lo + w - v) / w)
                              : v;
    }
    return out;
}

} // namespace

// ------------------------------------------------------------------------------------------------- set-up

// The legs' constants of this frame, from the pose as first solved; the feet's states at the very first
// frame.
void SlopeFrame::feetSetUp() {
    const rig::Bone& shank = body_.bone(ShankR);
    legLen = (math::length(shank.at) + math::length(shank.to)) * S;
    Tl = math::length(shank.at);
    Sl = math::length(shank.to);
    fwP = math::rotate(r.bones[Pelvis].rotation, {1, 0, 0});
    dnP = math::rotate(r.bones[Pelvis].rotation, {0, -1, 0});
    fwdW = math::rotate(Rw, {1, 0, 0});
    upW = math::rotate(Rw, {0, 1, 0});
    const rig::Dof& footDof = *body_.bone(FootR).dof;
    dfLim = footDof.a.maxDeg - 2;
    pfLim = footDof.a.minDeg + 2;
    // (soft reach: an ankle nearer the leg's length than C.soft cm comes in smoothly, toward 0.995 of it -
    // the knee straightens gradually instead of snapping straight when a target goes out of reach; Nicholas's
    // soft IK - and one nearer the hip than the knee's flexion allows - 138 of its 142 deg - goes out to it
    // the same way)
    dIn = std::sqrt(Tl * Tl + Sl * Sl + 2 * Tl * Sl * std::cos(138 * d2r)) * S;
    // (it comes in over the entry, kE: the gait's planted leg is nearly straight in mid-stance)
    swR = (C.softWalk + (C.soft - C.softWalk) * kA) * S;
    if (st.feetPlaced) {
        return;
    }
    st.feetPlaced = true;
    for (const Side s : sides) {
        SlopeFoot& f = st.feetState[index(s)];
        f = SlopeFoot{};
        if (st.feetBefore) {
            // (the last pose's feet)
            const SlopeFootBefore& f0 = (*st.feetBefore)[index(s)];
            // (a landing's feet are not on a steep slope yet: they step onto it)
            constexpr double off = 5; // cm
            const std::optional<double> ground = in.inBox ? surfaceAt(f0.tip.x) : std::nullopt;
            f.stance = f0.stance && !(ground && std::abs(*ground - f0.tip.y) > off * S);
            f.tip = f0.tip;
            f.pitch = f0.pitch;
            f.from = f0.tip;
            f.fromPitch = f0.pitch;
            f.fromVelocity = f0.velocity;
            f.entry = !f.stance;
            // (into a run the foot goes on in the air as if the last step had been one up this slope; what it
            // is off that path by goes as it does after a wait)
            f.joins = f.entry && haste >= 0.5;
            if (f.joins) {
                f.hold = SlopeFoot::Hold{f0.tip + f0.velocity * dt, f0.pitch};
            }
            f.kneeDirection = f0.kneeDirection;
            f.toeDeg = f0.toeDeg;
            f.ankleAtStart = f0.ankle;
        } else {
            // (no last pose: standing on the slope below the hips)
            const double xx = x + side * (s == Side::Right ? -6 : 6) * S;
            f.stance = true;
            f.tip = {xx, surfaceAt(xx).value_or(y), templateSolved.points[sided(TipR, s)].z};
            f.pitch = pitchAt(aP);
        }
    }
}

// ------------------------------------------------------------------------------------------------ geometry

Vec3 SlopeFrame::ankleOf(Quat foot, Vec3 tip) const {
    return math::madd(tip, math::rotate(foot, tuning_.tipF), -S);
}

// A foot's own toes - C.toeT: they are bent as the last pose had them and straighten over toeT.
double SlopeFrame::toeBend(Side s) const {
    const SlopeFoot& f = st.feetState[index(s)];
    return f.toeDeg != 0 ? f.toeDeg * (1 - smoothstep(st.seconds / C.toeT)) : 0;
}

// The shoe tip in the foot's frame with them.
Vec3 SlopeFrame::tipInFoot(Side s) const {
    const double a = toeBend(s);
    if (std::abs(a) < 0.01) {
        return tuning_.tipF;
    }
    const Vec3 tP = body_.skeleton().points()[sided(TipR, s)].offset;
    const Vec3 d = math::rotate(rig::paramsToQuat(body_.bone(sided(ToesR, s)), {a, 0, 0}), tP) - tP;
    return {tuning_.tipF.x + d.x, tuning_.tipF.y + d.y, 0};
}

Vec3 SlopeFrame::tipOfSide(Side s, Quat foot, Vec3 ankle) const {
    return math::madd(ankle, math::rotate(foot, tipInFoot(s)), S);
}

Vec3 SlopeFrame::ankleOfSide(Side s, Quat foot, Vec3 tip) const {
    return math::madd(tip, math::rotate(foot, tipInFoot(s)), -S);
}

// The drawn ankle against the one this foot's tip and pitch give here - the last pose's foot also turned to
// the side: the difference is gone over the entry, kE.
std::optional<Vec3> SlopeFrame::ankleOffset(Side s) {
    SlopeFoot& f = st.feetState[index(s)];
    if (!f.ankleAtStart || kE >= 1) {
        return std::nullopt;
    }
    if (!f.ankleOffset) {
        const bool own = f.from && !f.joins; // (a foot that joins the slope's swing starts elsewhere on it)
        f.ankleOffset =
            *f.ankleAtStart -
            ankleOfSide(s, pitchRotation(own && f.fromPitch ? *f.fromPitch : f.pitch), own ? *f.from : f.tip);
    }
    return *f.ankleOffset * (1 - kE);
}

Quat SlopeFrame::pitchRotation(double pitchDeg) const {
    return Rw * math::rotZ(pitchDeg * d2r);
}

// The foot's pitch: flat on gentle ground, the heel up as it steepens, level from ~55 deg.
double SlopeFrame::pitchAt(double a) const {
    return lerpTable(C.pitch, std::max(0.0, a));
}

// The knee's pole: square to the hip-ankle line in the body's side plane, on its front side - the knee bends
// one way whatever the leg points to: forward of a leg hanging down, up from a leg reaching up the slope.
Vec3 SlopeFrame::kneePoleFor(Vec3 hip, Vec3 ankle) const {
    const Vec3 dd = ankle - hip;
    const double dx = math::dot(dd, fwdW);
    const double dy = math::dot(dd, upW);
    return math::normalized(fwdW * -dy + upW * dx);
}

// -1: the shoe tip is too far down - out of reach, the hip extended -, 1: too far up - the knee, the hip
// flexed, the shank tipped back -, 0: in the room. Swing: only the hip's flexion counts - a moving foot may
// be under the buttock, the knee folded, the shank back.
int SlopeFrame::legAt(Vec3 hip, Vec3 tip, Quat foot, bool swing) const {
    const Vec3 vv = (ankleOf(foot, tip) - hip) * (1 / S);
    const double d = math::length(vv);
    const double th = std::atan2(math::dot(vv, fwP), math::dot(vv, dnP)) / d2r;
    if (swing) {
        const double cA = (Tl * Tl + d * d - Sl * Sl) / (2 * Tl * std::max(1e-6, d));
        const double al = d >= Tl + Sl ? 0 : std::acos(clampJs(-1, 1, cA)) / d2r;
        return th + al > C.flexSwing ? 1 : 0;
    }
    if (d > C.reach * (Tl + Sl) || -th > C.ext) {
        return -1;
    }
    const double cK = (Tl * Tl + Sl * Sl - d * d) / (2 * Tl * Sl);
    const double knee = 180 - std::acos(clampJs(-1, 1, cK)) / d2r;
    const double cA = (Tl * Tl + d * d - Sl * Sl) / (2 * Tl * std::max(1e-6, d));
    const double al = std::acos(clampJs(-1, 1, cA)) / d2r;
    // (the shank's tilt: the leg's line from the world vertical, the thigh al ahead of it, the shank behind)
    const double lineV = std::atan2(math::dot(vv, fwdW), -math::dot(vv, upW)) / d2r;
    const double shankBack = -(lineV - (knee - al));
    return knee > C.knee2 || th + al > C.flex || shankBack > C.shank ? 1 : 0;
}

// THE LEG'S ROOM on a plane of angle a through `base` from a hip at `hip`: [lo, hi] cm along it - the lowest
// place down the slope the planted shoe tip can be (the leg's reach, the hip's extension) and the highest
// (the knee's and the hip's flexion).
SlopeRoom SlopeFrame::room(Vec3 hip, Vec3 base0, double a, const Frame& fr) const {
    const Quat Rf = pitchRotation(pitchAt(a));
    const auto at = [&](double m) { return legAt(hip, math::madd(base0, fr.along, m * S), Rf, false); };
    std::optional<double> lo;
    std::optional<double> hi;
    int prev = -1;
    for (double m = -150; m <= 80; m += 4) {
        const int k = at(m);
        if (!lo && k == 0) {
            lo = m;
        }
        if (lo && k == 1 && prev == 0) {
            hi = m;
            break;
        }
        prev = k;
    }
    if (!lo) {
        return {-40, -40};
    }
    if (!hi) {
        hi = 80;
    }
    double a0 = *lo - 4;
    double a1 = *lo;
    for (int k = 0; k < 7; k++) {
        const double mm = (a0 + a1) / 2;
        if (at(mm) == 0) {
            a1 = mm;
        } else {
            a0 = mm;
        }
    }
    const double loOut = a1;
    a0 = *hi - 4;
    a1 = *hi;
    for (int k = 0; k < 7; k++) {
        const double mm = (a0 + a1) / 2;
        if (at(mm) == 0) {
            a0 = mm;
        } else {
            a1 = mm;
        }
    }
    return {loOut, a0};
}

Vec3 SlopeFrame::softReach0(Vec3 hip, Vec3 ankle) const {
    const Vec3 dd = ankle - hip;
    const double d = math::length(dd);
    const double sw = swR;
    const double d0 = legLen * 0.995 - sw;
    const double d1 = dIn + sw;
    if (d < d1) {
        const Vec3 dn = d > 1e-3 * S ? dd : upW * -1;
        return math::madd(
            hip, dn, (d1 - sw * (1 - std::exp(-(d1 - d) / sw))) / std::max(1e-3 * S, d > 1e-3 * S ? d : 1));
    }
    return d <= d0 ? ankle : math::madd(hip, dd, (d0 + sw * (1 - std::exp(-(d - d0) / sw))) / d);
}

Vec3 SlopeFrame::softReach(Vec3 hip, Vec3 ankle) const {
    return kE >= 1 ? softReach0(hip, ankle) : math::lerp(ankle, softReach0(hip, ankle), kE);
}

// (a leg folded to its limit - the gait's swing foot handed over at the buttocks in a run - has no hip-ankle
// line to be square to: the knee keeps the side it had, last frame's, blended into the square pole as the leg
// opens from 0.3 to 0.6 of its length)
Vec3 SlopeFrame::poleOf(Side s, Vec3 hip, Vec3 ankle) const {
    const Vec3 pl = kneePoleFor(hip, ankle);
    const std::optional<Vec3>& kd = st.feetState[index(s)].kneeDirection;
    if (!kd) {
        return pl;
    }
    const double w = smoothstep((math::length(ankle - hip) / legLen - 0.3) / 0.3);
    return w >= 1 ? pl : math::normalized(math::lerp(*kd, pl, w));
}

// A leg to its shoe tip at a pitch (world, toes up): the IK; the ankle's limits lower or raise the pitch (the
// heel up, about the tip). A planted foot keeps its tip: the heel rises about it; a moving one keeps its
// ankle on the path and its foot turns as far toward the pitch as the ankle goes: no feedback from the foot
// to the leg.
SlopeLeg SlopeFrame::legTo(Side s, Vec3 tip, double pitch0, bool planted) {
    const rig::Skeleton& skeleton = body_.skeleton();
    double p = pitch0;
    SlopeLeg out;
    const std::optional<Vec3> aO = ankleOffset(s);
    const Vec3 ank0 =
        aO ? ankleOfSide(s, pitchRotation(pitch0), tip) + *aO : ankleOfSide(s, pitchRotation(pitch0), tip);
    const Bone thighId = sided(ThighR, s);
    const Bone shankId = sided(ShankR, s);
    const rig::Bone& tb = body_.bone(thighId);
    const rig::Bone& sb = body_.bone(shankId);
    const rig::Bone& fb = body_.bone(sided(FootR, s));
    // (the planted foot's pitch found by a relaxed iteration - three plain steps did not settle where the
    // shank turns with the pitch; what is left over the ankle turns, as a moving one)
    double a = 0;
    for (int it = 0; it < (planted ? 8 : 1); it++) {
        const Quat Rf = pitchRotation(p);
        const Vec3 Hp = r.bones[thighId].start;
        const Vec3 aT =
            softReach(Hp, planted ? (aO ? ankleOfSide(s, Rf, tip) + *aO : ankleOfSide(s, Rf, tip)) : ank0);
        const Vec3 P0 = poleOf(s, Hp, aT);
        const auto two = [&](Vec3 pl) { return rig::twoBone(skeleton, r, thighId, shankId, aT, pl, 1); };
        rig::LimbRotations ik = two(P0);
        // (the hip's swing is an ellipse - its flexion and its abduction together: the knee turned in toward
        // the leg's plane until the hip allows it)
        if (ellOut(tb, ik.upper) > 1) {
            const Vec3 P1 = kneePoleFor(Hp, aT);
            for (const double k : {0.25, 0.5, 0.75, 1.0}) {
                const rig::LimbRotations ik2 = two(math::normalized(math::lerp(P0, P1, k)));
                if (ellOut(tb, ik2.upper) < ellOut(tb, ik.upper)) {
                    ik = ik2;
                }
                if (ellOut(tb, ik.upper) <= 1) {
                    break;
                }
            }
        }
        Quat qU = ik.upper;
        Quat qL = ik.lower;
        Vec3 knee = ik.middle;
        Vec3 ank = ik.end;
        const auto reFk = [&] {
            const Quat RU = r.bones[Pelvis].rotation * qU;
            knee = math::madd(Hp, math::rotate(RU, sb.at), S);
            ank = math::madd(knee, math::rotate(RU * qL, sb.to), S);
        };
        // (a moving leg comes to its hip's and knee's limits softly - the forward kinematics clamps them
        // hard: a swing waiting at the hip's flexion limit jumped 14 cm frame to frame; over the entry, kE)
        if (!planted) {
            const rig::JointParams pu = rig::quatToParams(tb, qU);
            const rig::JointParams pk = rig::quatToParams(sb, qL);
            const double kS = std::min(1.0, kE);
            const auto soft = [&](const rig::Dof& dof, rig::JointParams q) {
                const rig::JointParams sj = softJoint(dof, q);
                return rig::JointParams{q.x + (sj.x - q.x) * kS, q.y + (sj.y - q.y) * kS,
                                        q.z + (sj.z - q.z) * kS};
            };
            const rig::JointParams su = soft(*tb.dof, pu);
            const rig::JointParams sk = soft(*sb.dof, pk);
            if (std::abs(su.x - pu.x) > 1e-4 || std::abs(su.y - pu.y) > 1e-4 ||
                std::abs(su.z - pu.z) > 1e-4 || std::abs(sk.x - pk.x) > 1e-4 ||
                std::abs(sk.y - pk.y) > 1e-4 || std::abs(sk.z - pk.z) > 1e-4) {
                qU = rig::paramsToQuat(tb, su);
                qL = rig::paramsToQuat(sb, sk);
                reFk();
            }
        }
        // (what is left past the limits as the forward kinematics will draw it: the foot's place as drawn - a
        // swing lands once it got there, a planted foot leaves when it cannot stay)
        {
            const rig::JointParams pu = rig::quatToParams(tb, qU);
            const rig::JointParams pk = rig::quatToParams(sb, qL);
            const rig::JointParams cu = rig::clampParams(tb, pu);
            const rig::JointParams ck = rig::clampParams(sb, pk);
            if (std::abs(cu.x - pu.x) > 1e-3 || std::abs(cu.y - pu.y) > 1e-3 ||
                std::abs(cu.z - pu.z) > 1e-3 || std::abs(ck.x - pk.x) > 1e-3 ||
                std::abs(ck.y - pk.y) > 1e-3 || std::abs(ck.z - pk.z) > 1e-3) {
                qU = rig::paramsToQuat(tb, cu);
                qL = rig::paramsToQuat(sb, ck);
                reFk();
            }
        }
        const Quat Rsh = (r.bones[Pelvis].rotation * qU) * qL;
        const Quat qF = math::conjugate(Rsh) * Rf;
        a = rig::quatToParams(fb, qF).x;
        out = SlopeLeg{qU, qL, qF, p, ank, knee};
        if (!planted) {
            break;
        }
        const double pn = std::max(-40.0, a > dfLim + 0.05   ? p - (a - dfLim)
                                          : a < pfLim - 0.05 ? p + pfLim - a
                                                             : p);
        if (std::abs(pn - p) < 0.05) {
            break;
        }
        p += (pn - p) * (it < 2 ? 1 : 0.6);
    }
    const double ac = std::max(pfLim, std::min(dfLim, a));
    if (ac != a) {
        out.foot = out.foot * math::rotZ((ac - a) * d2r);
        out.pitch += ac - a;
    }
    return out;
}

// ------------------------------------------------------------------------------------------- the footholds

// The place `distance` farther up along the smoothed surface: over a slope's foot and its top the way across
// is another one than along the ground here.
double SlopeFrame::farther(double from, double distance) {
    constexpr int parts = 6;
    double at = from;
    for (int i = 0; i < parts; ++i) {
        const double part = side * distance / parts;
        const double half = at + part / 2 * std::cos(angleAt(at) * d2r);
        at += part * std::cos(angleAt(half) * d2r);
    }
    return at;
}

// Where a foot landing in `phaseLeft` of the cycle would land: the body's place at its touchdown (the rest of
// the cycle's distance, as far as the body moves), from there as low as the leg reaches plus the stance.
SlopeFrame::Target SlopeFrame::target(Side s, double phaseLeft) {
    const double dRem = aheadOf(phi, phaseLeft) * Lc * mv;
    double xf = x + side * dRem * std::cos(aP * d2r) * S;
    if (haste > 0) {
        xf += (farther(x, dRem * S) - xf) * haste;
    }
    const double af = std::max(0.0, angleAt(xf));
    const Frame fr = frameOf(af);
    const Hips landing = hipsOver(xf, af, fr);
    const Vec3 Bf = landing.foot;
    const Vec3 Hp = landing.at + (r.bones[sided(ThighR, s)].start - r.bones[Pelvis].start);
    const SlopeRoom rm = room(Hp, Bf, af, fr);
    st.room = rm;
    // (a swing taken over from the gait too: the gait's rhythm goes on - kA -, its step lands ahead as the
    // walk's; the walk's - kA 0 -: the stance about the hip, its touchdown walkAhead of half of it ahead of
    // the hip across - the hip is off the slope along its normal, behind its foot point there -, within the
    // room)
    const double aC = rm.lo + 2 + std::max(0.0, std::min(Dst, rm.hi - rm.lo - 4)) +
                      C.stanceUp * (1 - haste) * std::max(0.0, rm.hi - C.topGap - rm.lo - 2 - Dst);
    const double cf = std::cos(af * d2r);
    const double aW0 = Dst / 2 + (C.walkAhead - std::sin(af * d2r) * hipShare(af) * hip0) / std::max(0.3, cf);
    const double aW = std::max(rm.lo + 2, std::min(std::max(rm.lo + 2, rm.hi - 2), aW0));
    double aT = aW + (aC - aW) * kA;
    // (where she stops the feet would come to stand side by side, her knees at her chest: the right one
    // stands above the left, or below it where the leg has no room above)
    if (in.inBox && mv < 1) {
        const SlopeFoot& oth = st.feetState[index(other(s))];
        const double apart = s == Side::Right ? C.inBox.apart : -C.inBox.apart;
        double rest = aT + apart / 2;
        if (oth.stance) {
            const double there = side * (oth.tip.x - Bf.x) / S / cf;
            const bool fits = there + apart <= rm.hi && there + apart >= rm.lo;
            rest = fits ? there + apart : there - apart;
        }
        aT += (std::clamp(rest, rm.lo, std::max(rm.lo, rm.hi)) - aT) * (1 - mv) * kA;
    }
    double xt = Bf.x + side * aT * std::cos(af * d2r) * S;
    std::optional<double> g = surfaceAt(xt);
    // (on the surface itself - over a slope's top it is above the slope's line, at the hip's height: then
    // down the slope until the leg has room for it, 4 cm at a time)
    {
        const Quat Rf = pitchRotation(pitchAt(af));
        double m = aT;
        for (int k = 0; k < 30 && g && legAt(Hp, {xt, *g, 0}, Rf, false) == 1 && m > rm.lo - 40; k++) {
            m -= 4;
            xt = Bf.x + side * m * std::cos(af * d2r) * S;
            g = surfaceAt(xt);
        }
    }
    // (the toes up no more than the ground from the heel to the tip rises: over a slope's top the foot lands
    // on the level ground beyond it with the slope's pitch - its heel in the ground, the swing lifted it 9
    // cm)
    const double pT = pitchAt(af);
    const double run = 26.3 * S * std::cos(pT * d2r);
    const std::optional<double> gh = surfaceAt(xt - side * run);
    const double pF = g && gh ? std::min(pT, std::atan2(*gh - *g, run) / d2r) : pT;
    return {{xt, g ? *g : Bf.y - aT * std::sin(af * d2r) * S, templateSolved.points[sided(TipR, s)].z}, pF};
}

// Each foot: let go of the ground at the end of its stance, move on its path, land where the body will be.
void SlopeFrame::footsteps() {
    for (const Side s : sides) {
        SlopeFoot& f = st.feetState[index(s)];
        const double p = std::fmod(phi + (s == Side::Right ? 0 : 0.5), 1.0);
        const bool wrap = f.phase && p < *f.phase - 0.5;
        f.drawnU0 = f.drawnU; // (last frame's: legs() runs twice a frame)
        f.phase = p;
        if (f.stance) {
            if (wrap) {
                f.early = false;
            }
            // (not while the other foot is in the air, from the walk into the climb: a swing landing late -
            // waiting for the body - and this one leaving on time had both in the air, a leap; in the climb
            // itself - kA 1 - a foot held so was let go only by its reach, a jerk at the knee)
            const SlopeFoot& oth = st.feetState[index(other(s))];
            if (!f.early && p >= duty && !wrap && mv > 0.01 && (oth.stance || kA > 0.9)) {
                f.stance = false;
                f.liftPhase = p;
                f.u = 0;
                f.wrapped = false;
                f.from = f.tip;
                f.fromPitch = f.pitch;
                f.fromVelocity = Vec3{0, 0, 0};
            }
        } else if (wrap) {
            f.wrapped = true;
        }
        if (f.stance) {
            continue;
        }
        if (!f.liftPhase) {
            f.liftPhase = f.joins ? std::min(p, duty) : p;
            f.u = 0;
            f.wrapped = false;
        }
        const double uP =
            std::min(1.0, ((f.wrapped ? p + 1 : p) - *f.liftPhase) / std::max(1e-6, 1 - *f.liftPhase));
        // A step inherited near the end of its phase still has a while to land.
        f.u = std::min({1.0, f.entry && !f.joins ? f.u + dt / C.entryT : 1.0,
                        std::max(f.u + (1 - mv) * dt / C.swingT, uP)});
        // (the target is predicted anew every frame and moves on as the place the body will be at changes -
        // over a slope's top by 40 cm in a frame: the swing follows it by a critically damped spring, its x
        // and its pitch, on the surface below)
        // (a step inherited late lands later than its phase says: the body is farther by then)
        double left = f.wrapped ? 0 : 1 - p;
        if (f.entry && !f.joins && in.cycle) {
            left += std::max(0.0, (1 - f.u) * C.entryT * in.cycle->frequencyHz - left) * haste;
        }
        const Target tg = target(s, left);
        if (!f.aim || !(dt > 0)) {
            f.aim = SlopeFoot::Aim{tg.tip.x, 0, tg.pitch, 0, std::nullopt, 0};
        } else {
            SlopeFoot::Aim& A = *f.aim;
            followCritically(A.x, A.vx, tg.tip.x, C.aimW, dt);
            followCritically(A.pitch, A.vPitch, tg.pitch, C.aimW, dt);
        }
        // (its height too: the surface below can step - two faces meeting)
        const std::optional<double> gA = surfaceAt(f.aim->x);
        const double yT = gA ? *gA : tg.tip.y;
        if (!f.aim->y || !(dt > 0)) {
            f.aim->y = yT;
            f.aim->vy = 0;
        } else {
            followCritically(*f.aim->y, f.aim->vy, yT, C.aimW, dt);
        }
        // (on the surface itself by the swing's end: followed, the height lagged into the ground)
        f.to = {f.aim->x, *f.aim->y + (yT - *f.aim->y) * smoothstep((f.u - 0.7) / 0.3), tg.tip.z};
        f.toPitch = f.aim->pitch;
        f.hasTo = true;
        if (f.joins) {
            f.from = math::madd(f.to, frameOf(angleAt(f.to.x)).along, -Lc * S);
            f.fromPitch = f.toPitch;
        }
        // contact: where the swing ends - once the leg got the foot there (short: last frame's drawn shoe tip
        // off its path; at a slope's kink the swing's end can lie past the knee's and the hip's flexion:
        // landed short there, the planted foot slid onto its hold), waiting for the body at most C.landWait s
        if (f.u >= 1) {
            f.waited = f.waited.value_or(0) + dt;
        }
        const bool isShort = f.shortCm && *f.shortCm > 1.5 * S && f.waited && *f.waited < C.landWait;
        // (`uE < 0.999` as JavaScript has it: a cleared value counts as 0, one never set as not smaller)
        const bool drawnEarly = f.drawnU ? *f.drawnU < 0.999 : f.drawnUCleared;
        if (f.u >= 1 && !drawnEarly && !(f.holdOffset && math::length(*f.holdOffset) > 0.3 * S) && !isShort) {
            f.stance = true;
            f.tip = f.to;
            f.pitch = f.toPitch;
            f.early = !f.wrapped;
            f.liftPhase.reset();
            f.entry = f.joins = false;
            f.aim.reset();
            f.drawnU.reset();
            f.drawnUCleared = true;
            f.hold.reset();
            f.holdOffset.reset();
            f.waited = 0;
            f.shortCm.reset();
        }
    }
}

// ---------------------------------------------------------------------------------------- the swing's path

// How far along its way a swing is. A steady climb's is the minimum jerk from rest to rest; there the foot of
// a run would stay behind the body for half of the swing and then have to pass it at twice its speed. It goes
// with the body instead: off the ground and onto it within `C.kickOff` of the swing, and between them past
// the hip evenly.
double SlopeFrame::swingShare(double u) const {
    const double steady = math::minimumJerk(u);
    if (haste <= 0) {
        return steady;
    }
    const double withBody = std::clamp(1 - Dst / std::max(1.0, Lc), 0.0, 1.0);
    const auto behind = [&](double w) { return w < C.kickOff ? w * std::pow(1 - w / C.kickOff, 3) : 0.0; };
    const double run = steady + (u - behind(u) + behind(1 - u) - steady) * withBody;
    return steady + (run - steady) * haste;
}

// The swing's path: from `from` to `to`, minimum jerk, the start's speed carried (a swing taken over), lifted
// along D and kept above the ground point by point - its tip and its heel - by C.clear cm in the swing's
// middle, none at its ends: over the top of a slope the straight path would cut the edge.
Vec3 SlopeFrame::swingAt(const SlopeFoot& f, double u, double p) {
    const std::optional<SlopeCycle>& cyc = in.cycle;
    const double lp = f.liftPhase.value_or(0);
    const double Tsw = std::max(0.05, cyc ? (1 - lp) / std::max(0.5, cyc->frequencyHz)
                                          : (1 - lp) * Lc / 100 / std::max(0.3, v));
    Vec3 P = math::lerp(*f.from, f.to, swingShare(u)) + D * (swingLift * math::bell(u) * S);
    // (its start's speed carried at most C.carry cm - the gait's swing foot comes at up to 10 m/s -, and as
    // far as the body itself goes when she runs on up the slope)
    if (f.fromVelocity && !f.joins) {
        const double n = math::length(*f.fromVelocity) * Tsw * 0.2;
        const double most = (C.carry + haste * 100 * v * Tsw * 0.2) * S;
        P = math::madd(P, *f.fromVelocity, Tsw * minimumJerkVelocity(u) * (n > most ? most / n : 1));
    }
    const double cl = C.clear * S * 4 * u * (1 - u);
    const Vec3 heel = math::madd(P, math::rotate(pitchRotation(p), tuning_.heelF - tuning_.tipF), S);
    // (softly: lifted by softplus of the depth, 1.5 cm wide - lifted exactly, the foot's speed changed at
    // once where the path met a steep face)
    double up = -infinity;
    for (const Vec3& q : {P, heel}) {
        const std::optional<double> g = surfaceAt(q.x);
        if (g) {
            up = std::max(up, q.y - (*g - cl));
        }
    }
    // (from the plain lift at the swing's start: the softplus is ln 2 x 1.5 cm at no depth - a foot on the
    // ground rose 1 cm in the swing's first frame)
    const double wS = 1.5 * S;
    const double k0 = smoothstep(u / 0.15);
    if (up > -6 * wS) {
        P = {P.x,
             P.y - (k0 * (up > 20 * wS ? up : wS * std::log1p(std::exp(up / wS))) +
                    (1 - k0) * std::max(0.0, up)),
             P.z};
    }
    // (and no farther over it than its lift takes it: over the foot of a slope the straight path went by the
    // hip's height, where a runner's leg could not follow)
    if (const std::optional<double> g = haste > 0 ? surfaceAt(P.x) : std::nullopt) {
        const double upright = std::cos(angleAt(P.x) * d2r);
        const double high = (*g - P.y) * upright - (swingLift * math::bell(u) + C.overBend) * S;
        P.y += haste * wS * std::log1p(std::exp(std::min(50.0, high / wS))) / std::max(0.3, upright);
    }
    return P;
}

// ----------------------------------------------------------------------------------------------- the legs

// Each leg to its shoe tip; returns how far a knee is in the slope (cm, along its normal; -infinity for
// none).
double SlopeFrame::legs() {
    double kneeIn = -infinity;
    for (const Side s : sides) {
        SlopeFoot& f = st.feetState[index(s)];
        Vec3 tip;
        double p = 0;
        if (f.stance) {
            tip = f.tip;
            p = f.pitch;
        } else {
            // (no further along its path than the leg reaches from the hip now: over a slope's top the path
            // rises to the level beyond it, at the hip's height before the hip climbs there - the hip flexed
            // past its range, the leg folded over; the swing waits on its way for the body, and lands only
            // once it got there)
            const auto pAt = [&](double uu) {
                return *f.fromPitch + (f.toPitch - *f.fromPitch) * math::minimumJerk(uu);
            };
            const Vec3 hipP = r.bones[sided(ThighR, s)].start;
            double u = f.u;
            const auto blocked = [&](double uu) {
                return legAt(hipP, swingAt(f, uu, pAt(uu)), pitchRotation(pAt(uu)), true) == 1;
            };
            // (where it stood last frame blocked too - the path moves on with its target, the point at a
            // fixed u with it: the foot stays where it stood in the world, `hold`, no step back)
            const double a00 = f.drawnU0 ? std::min(u, *f.drawnU0) : 0;
            bool held = false;
            if (u > a00 && blocked(u)) {
                if (!blocked(a00)) {
                    double a0 = a00;
                    double a1 = u;
                    for (int k = 0; k < 10; k++) {
                        const double m = (a0 + a1) / 2;
                        if (blocked(m)) {
                            a1 = m;
                        } else {
                            a0 = m;
                        }
                    }
                    u = a0;
                } else {
                    u = a00;
                    held = f.hold.has_value();
                }
            }
            // (and it comes out of a wait no faster than its path allows: the wait's end moves on at most
            // 1/swingT)
            if (f.drawnU0 && dt > 0) {
                u = std::min(u, *f.drawnU0 + dt / C.swingT * (1.5 + 1.5 * haste));
            }
            f.drawnU = u;
            p = pAt(u);
            tip = swingAt(f, u, p);
            // (out of a wait the foot goes from where it waited back onto its path by a critically damped
            // spring)
            if (f.joins && !f.drawnU0) {
                const double du = 0.01;
                const Vec3 on = swingAt(f, std::min(1.0, u + du), p) - swingAt(f, u, p);
                const double rate = in.cycle ? in.cycle->frequencyHz / std::max(0.05, 1 - *f.liftPhase) : 0;
                f.holdOffset = f.hold->tip - tip;
                f.holdOffsetV = *f.fromVelocity - on * (rate / du);
                f.holdOffsetPitch = f.hold->pitch - p;
                f.holdOffsetPitchV = 0;
            } else if (held) {
                f.holdOffset = f.hold->tip - tip;
                f.holdOffsetV = {0, 0, 0};
                f.holdOffsetPitch = f.hold->pitch - p;
                f.holdOffsetPitchV = 0;
            } else if (f.holdOffset && dt > 0) {
                Vec3& o = *f.holdOffset;
                for (std::size_t i = 0; i < 3; i++) {
                    followCritically(o[i], f.holdOffsetV[i], 0, C.holdW, dt);
                }
                followCritically(f.holdOffsetPitch, f.holdOffsetPitchV, 0, C.holdW, dt);
                if (math::length(o) < 1e-4 && std::abs(f.holdOffsetPitch) < 1e-3) {
                    f.holdOffset.reset();
                }
            }
            if (f.holdOffset) {
                tip = tip + *f.holdOffset;
                p += f.holdOffsetPitch;
            }
            f.hold = SlopeFoot::Hold{tip, p};
        }
        SlopeLeg L = legTo(s, tip, p, f.stance);
        // (late in a swing the foot turns over to how it will stand - its tip on the hold, the heel up as far
        // as the ankle needs: kept on its ankle to the contact the tip hung 10 cm below the hold and the knee
        // jumped 19 cm)
        if (!f.stance && f.drawnU && *f.drawnU > C.anchorU) {
            const SlopeLeg L2 = legTo(s, tip, p, true);
            const double k = smoothstep((*f.drawnU - C.anchorU) / (1 - C.anchorU));
            const double pB = L.pitch + (L2.pitch - L.pitch) * k;
            L = legTo(s, tipOfSide(s, pitchRotation(pB), math::lerp(L.ankle, L2.ankle, k)), pB, false);
        }
        if (f.stance) {
            f.pitch = std::min(f.pitch, L.pitch); // (the heel risen stays up)
        } else {
            f.shortCm = math::length(tipOfSide(s, pitchRotation(L.pitch), L.ankle) - tip);
        }
        {
            const double ta = toeBend(s);
            pose.setRotation(sided(ThighR, s), L.thigh);
            pose.setRotation(sided(ShankR, s), L.shank);
            pose.setRotation(sided(FootR, s), L.foot);
            pose.setRotation(
                sided(ToesR, s),
                std::abs(ta) < 0.01 ? Quat{} : rig::paramsToQuat(body_.bone(sided(ToesR, s)), {ta, 0, 0}));
        }
        feetOut[index(s)] = L;
        hasFeetOut[index(s)] = true;
        f.kneeDirection = math::normalized(L.knee - r.bones[sided(ThighR, s)].start);
        // (a knee in the slope: how far, along its normal)
        const std::optional<double> g = surfaceAt(L.knee.x);
        if (g) {
            kneeIn = std::max(kneeIn, (8 * S - (*g - L.knee.y) * std::cos(ang * d2r)) / S);
        }
    }
    return kneeIn;
}

// The legs, then the pelvis held up by those that hold it, the legs again over the pelvis's last place, and
// the feet that must let go.
void SlopeFrame::legsStage() {
    // the swing's path: lifted along D, off the ground by `swingLift` in its middle
    swingLift = C.liftWalk + (lerpTable(C.lift, v) - C.liftWalk) * kA;
    const double kick = lerpTable(C.kick, aP);
    D = math::normalized(math::lerp(nU, {-side, 0, 0}, kick));
    D = D * (1 / std::max(0.5, math::dot(D, nU)));

    // the pelvis lifted while a knee is in the slope: a critically damped follow (no step)
    const double kIn = legs();
    const double liftT = std::max(0.0, st.lift + (kIn > -infinity ? kIn : -st.lift));
    if (!(dt > 0)) {
        st.lift = liftT;
        st.liftV = 0;
    } else {
        followCritically(st.lift, st.liftV, liftT, 18, dt);
    }
    const Vec3 root1 = pose.root;
    pose.root = rootAt(st.lift);
    placeRoot();
    // (the walk's reach: C.walkReach - the hips as the first pass had them, moved with the pelvis since -;
    // and wherever the wait or the carry hold the pelvis above the slope's own place: the trunk waits as long
    // as the legs hold it - held up, the planted foot left and the swing's could not land, both feet in the
    // air for half a metre) (and a planted foot while the other is in the air - the only one holding her: the
    // swing landing late, the body sinks on the standing leg until it lands; let go, it left and both were in
    // the air - `solo`, followed over 0.05 s; not on the climb itself, kA 1: there the swing lands up the
    // slope, and the pelvis sunk away from it - 31 cm)
    const double heldUp = smoothstep((rootAt(st.lift).y - pose.root.y) / (2 * S));
    const double wReach = std::max(1 - kA, heldUp);
    for (const Side s : sides) {
        SlopeFoot& f = st.feetState[index(s)];
        const SlopeFoot& o = st.feetState[index(other(s))];
        const double tg = f.stance && !o.stance ? 1 : 0;
        f.solo = !f.solo || !(dt > 0) ? tg : *f.solo + (tg - *f.solo) * (1 - std::exp(-dt / 0.05));
    }
    if (wReach > 0 || *st.feetState[0].solo > 0 || *st.feetState[1].solo > 0) {
        double drop = 0;
        const Vec3 mvR = pose.root - root1;
        const double wD = S;
        // (a planted foot where it stands; a swing near its end - from 0.6 of it - where it lands, by how
        // near)
        for (const Side s : sides) {
            const SlopeFoot& f = st.feetState[index(s)];
            if (!hasFeetOut[index(s)] || (!f.stance && !f.hasTo)) {
                continue;
            }
            const SlopeLeg& fO = feetOut[index(s)];
            const double kS = (f.stance ? 1 : smoothstep(((f.drawnU ? *f.drawnU : f.u) - 0.6) / 0.4)) *
                              std::max(wReach, f.stance ? *f.solo * std::min(1.0, 2 * (1 - kA)) : 0);
            if (kS <= 0) {
                continue;
            }
            const std::optional<Vec3> aO = ankleOffset(s);
            const Vec3 w0 = f.stance ? ankleOfSide(s, pitchRotation(fO.pitch), f.tip)
                                     : ankleOfSide(s, pitchRotation(f.toPitch), f.to);
            const Vec3 want = aO ? w0 + *aO : w0;
            const Vec3 Hs = r.bones[sided(ThighR, s)].start + mvR;
            const double dx = std::hypot(want.x - Hs.x, want.z - Hs.z);
            const double dy = want.y - Hs.y;
            const double Ls = legLen * 0.995 - 0.7 * swR;
            if (dx < Ls) {
                const double dr = dy - std::sqrt(Ls * Ls - dx * dx);
                drop = std::max(drop, kS * (dr > 20 * wD ? dr : wD * std::log1p(std::exp(dr / wD))));
            }
        }
        // (a runner's leg lets go of the ground sooner than it pulls her down)
        if (haste > 0) {
            const double most = C.runDrop * S;
            drop += (most * -std::expm1(-drop / most) - drop) * haste;
        }
        // (at once down, back up over 0.08 s: a foot lifting takes its share away in a frame - the pelvis
        // jumped up)
        drop = std::max(drop, st.drop && dt > 0 ? *st.drop * std::exp(-dt / 0.08) : 0);
        // (the entry's first frame: the last pose's pelvis, the drop carried in over the entry with the rest)
        bool first = false;
        if (st.wait && st.wait->carried && !st.wait->carriedDrop) {
            st.wait->carriedDrop = true;
            (*st.wait->carried)[1] -= drop;
            first = true;
        }
        st.drop = drop;
        if (!first) {
            pose.root.y += drop;
        }
    } else {
        st.drop = 0;
    }
    if (st.carry && kE >= 1) {
        st.carry.reset();
    }
    r = solve(body_, pose, fo);
    legs();
    // (the trunk waits as long as the legs hold it: a swing near its end short of its hold - out of the
    // waiting hip's reach - lowers the wait at the rate of what it lacks, C.waitDrop s; held up, a swing at
    // the slope's foot hung 9 cm above its hold for landWait, landed with its knee jumping 4.5 cm and left
    // again the next frame)
    if (st.wait && st.wait->up && dt > 0) {
        double sh = 0;
        for (const Side s : sides) {
            const SlopeFoot& f = st.feetState[index(s)];
            if (!f.stance && f.shortCm && *f.shortCm > 0) {
                sh = std::max(sh, *f.shortCm * smoothstep(((f.drawnU ? *f.drawnU : f.u) - 0.6) / 0.4));
            }
        }
        st.wait->drop += sh * dt / C.waitDrop;
    }
    // a planted foot out of the leg's reach (the body climbed on): it leaves now - before the leg would drag
    // it (the soft reach pulls an ankle out of reach in: the shoe tip off its hold more than 1.5 cm, away
    // from the hip)
    released = false;
    for (const Side s : sides) {
        SlopeFoot& f = st.feetState[index(s)];
        if (!f.stance) {
            continue;
        }
        const SlopeLeg& fo2 = feetOut[index(s)];
        const Vec3 Hs = r.bones[sided(ThighR, s)].start;
        const double d = math::length(fo2.ankle - Hs);
        const double ext = -rig::quatToParams(body_.bone(sided(ThighR, s)), fo2.thigh).x;
        // (its place with the entry's ankle offset, and the leg's full length allowed over the entry: the
        // walk's planted leg is straight in mid-stance - left out, the gait's planted foot left in the
        // entry's first frame)
        const std::optional<Vec3> aO = ankleOffset(s);
        const Vec3 w0 = ankleOfSide(s, pitchRotation(fo2.pitch), f.tip);
        const Vec3 want = aO ? w0 + *aO : w0;
        const bool drag = math::length(want - fo2.ankle) > 1.5 * S && math::length(want - Hs) > d;
        // (the walk's - kA 0 -: its foot leaves at the toe-off, the hip extended to ~20 deg more than the
        // climb lets it - left out, the gait's foot near its toe-off left in the entry's first frame)
        if ((d > legLen * (0.999 + 0.001 * (1 - kE)) || ext > C.ext + 3 + 20 * (1 - kA) || drag) &&
            (mv > 0.01 || in.inBox)) { // (at rest too: a landing's hips come up from where it bent them to)
            f.stance = false;
            f.liftPhase = f.phase;
            f.u = 0;
            f.wrapped = false;
            f.from = f.tip;
            f.fromPitch = f.pitch;
            f.fromVelocity = Vec3{0, 0, 0};
            f.early = false;
            f.to = *f.from;
            f.toPitch = *f.fromPitch;
            f.hasTo = true;
            released = true;
        }
    }
    // (and drawn as the swing it is now, this frame: drawn as a standing foot out of reach - the gait's on
    // its toes, its heel turned down about them - its ankle was 15 cm off for a frame)
    if (released) {
        legs();
    }
    // Carry the incoming knee through the first climbing step. Keep the shin's
    // direction and the reach solver's hold when the hip is too low for the next
    // foothold. Fade the drive before the shoe turns onto its support.
    if (st.from && st.from->approachMs > 0 && kE < 1) {
        const double run = smoothstep((st.from->approachMs - 1.6) / 5.4);
        const double drive = (3 + 9 * run) * (0.6 + 0.8 * in.styleLevel) * math::bell(st.seconds / C.enterT);
        for (const Side s : sides) {
            const SlopeFoot& f = st.feetState[index(s)];
            if (!f.entry || !f.drawnU || *f.drawnU >= C.anchorU) {
                continue;
            }
            const double free = 1 - smoothstep(*f.drawnU / C.anchorU);
            const Quat lift = math::rotZ(drive * free * d2r);
            const SlopeLeg& leg = feetOut[index(s)];
            pose.setRotation(sided(ThighR, s), leg.thigh * lift);
            pose.setRotation(sided(ShankR, s), math::conjugate(lift) * leg.shank);
        }
    }
}

} // namespace prkos::biped::detail
