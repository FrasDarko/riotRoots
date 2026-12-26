#include "prkos/motion/biped/roll.hpp"

#include "common.hpp"
#include "hermite.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/math/quaternion.hpp"
#include "prkos/motion/rig/ik.hpp"
#include "prkos/motion/rig/skeleton.hpp"
#include "propClear.hpp"
#include "surface.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>

namespace prkos::biped {

using math::Quat;
using math::smoothstep;
using math::Vec3;

namespace {

constexpr double pi = std::numbers::pi;

/// The roll's keys flat, as the prototype's ROLL_K: the legs (3), the lean, the round back, the right arm
/// (4), the left arm (4).
std::array<Keyed<13>, 7> flatKeys(const Tuning::Roll& R) {
    std::array<Keyed<13>, 7> K{};
    for (std::size_t i = 0; i < R.keys.size(); ++i) {
        const Tuning::Roll::Key& k = R.keys[i];
        K[i].key = k.u;
        std::array<double, 13>& v = K[i].values;
        v = {k.legs[0],    k.legs[1],    k.legs[2],    k.lean,       k.curl,       k.arms[0][0], k.arms[0][1],
             k.arms[0][2], k.arms[0][3], k.arms[1][0], k.arms[1][1], k.arms[1][2], k.arms[1][3]};
    }
    return K;
}

/// The legs' bones by side: thigh, shank, foot, toes.
constexpr std::array<Bone, 4> legBones{ThighR, ShankR, FootR, ToesR};

RollLeg legOf(const std::array<rig::JointParams, rig::maxBones>& j, Side s) {
    return {j[sided(ThighR, s)], j[sided(ShankR, s)], j[sided(FootR, s)], j[sided(ToesR, s)]};
}

rig::JointParams legPart(const RollLeg& leg, std::size_t k) {
    return k == 0 ? leg.thigh : k == 1 ? leg.shank : k == 2 ? leg.foot : leg.toes;
}

} // namespace

void rollStart(const Body& body, const Tuning& tuning, RollState& st, const RollStartInput& in) {
    st = RollState{};
    st.enterSeconds = in.enterSeconds && *in.enterSeconds != 0 && !std::isnan(*in.enterSeconds)
                          ? *in.enterSeconds
                          : tuning.roll.tEnter;
    const std::optional<Pose>& pp = in.prevPose;
    if (pp) {
        for (const Bone id : tuning.limb) {
            st.from[id] =
                pp->hasRotation(id) ? rig::quatToParams(body.bone(id), pp->rotations[id]) : pp->joints[id];
        }
    }
    if (pp && in.prevY) {
        st.prevRel = math::Vec2{pp->root.x - in.prevX.value_or(std::numeric_limits<double>::quiet_NaN()),
                                pp->root.y - *in.prevY};
    }
}

Pose roll(const Body& body, const Tuning& tuning, RollState& st, const RollInput& in) {
    const Tuning::Roll& RL = tuning.roll;
    const double S = body.unitsPerCm();
    const double yaw = in.yawDeg;
    const SolveOptions fo{.cheat = in.cheat};
    const std::array<rig::JointParams, rig::maxBones> base = in.base ? *in.base : namedPose("stand");
    const double dt = in.dtSeconds;
    // The pace: one roll per `dist` of ground, within its duration's bounds.
    const double v = std::abs(in.vx) / (100 * S);
    const double T =
        in.seconds > 0 ? in.seconds : std::max(RL.t[0], std::min(RL.t[1], RL.dist / std::max(1e-3, v)));
    st.tSeconds += dt;
    st.u = std::min(1.0, st.u + dt / T);
    const double u = st.u;
    const double t = st.tSeconds;
    // The shape at u: the legs, the lean, the round back, the arms.
    const std::array<Keyed<13>, 7> keys = flatKeys(RL);
    const std::array<double, 13> k = detail::hermiteVec<13>(keys, u);
    const double lean = k[3];
    const double curl = k[4];
    std::array<rig::JointParams, rig::maxBones> j = base;
    detail::leanTrunk(j, lean);
    j[Spine1].x += tuning.air.curl.spine1 * curl;
    j[Spine2].x += tuning.air.curl.spine2 * curl;
    j[Spine3].x += tuning.air.curl.spine3 * curl;
    j[Neck].x += tuning.air.curl.neck * curl;
    j[Neck].x += (RL.neck + 0.6 * lean) * curl;
    j[Head].x += RL.head * curl;
    const double enter = st.enterSeconds != 0 && !std::isnan(st.enterSeconds) ? st.enterSeconds : RL.tEnter;
    const double wIn = smoothstep(t / enter);
    std::array<rig::JointParams, rig::maxBones> cur{};
    for (const Side s : sides) {
        const std::size_t a = s == Side::Right ? 5 : 9;
        cur[sided(ThighR, s)] = {k[0], base[sided(ThighR, s)].y, 0};
        cur[sided(ShankR, s)] = {k[1], 0, 0};
        cur[sided(FootR, s)] = {k[2], 0, 0};
        cur[sided(UpperarmR, s)] = {k[a], k[a + 1], k[a + 2]};
        cur[sided(ForearmR, s)] = {k[a + 3], 0, base[sided(ForearmR, s)].z};
    }
    for (const Bone id : tuning.limb) {
        const std::optional<rig::JointParams>& f = st.from[id];
        j[id] = f && wIn < 1 ? math::lerp(*f, cur[id], wIn) : cur[id];
    }
    // The bat hand, before it comes down: the forearm turned so the bat lies along the ground.
    const std::array<double, 4>& bu = RL.batU;
    const double batK =
        smoothstep((u - bu[0]) / (bu[1] - bu[0])) * (1 - smoothstep((u - bu[2]) / (bu[3] - bu[2])));
    if (batK > 0) {
        j[ForearmR].z += RL.batTurn * batK;
    }
    // A released foot: from where the inverse kinematics had it into the keys.
    for (const Side s : sides) {
        const std::optional<RollRelease>& rl = st.released[index(s)];
        if (!rl) {
            continue;
        }
        const double w = smoothstep((t - rl->t0) / RL.release);
        for (std::size_t p = 0; p < legBones.size(); ++p) {
            const Bone b = sided(legBones[p], s);
            j[b] = math::lerp(legPart(rl->from, p), j[b], w);
        }
    }
    const std::array<double, 4>& tw = RL.tiltU;
    const double tiltK =
        smoothstep((u - tw[0]) / (tw[1] - tw[0])) * (1 - smoothstep((u - tw[2]) / (tw[3] - tw[2])));
    Pose pose;
    pose.joints = j;
    pose.yawDeg = yaw;
    pose.root = {0, 0, 0};
    pose.spin = u >= 1 ? 0 : -2 * pi * (u - std::sin(2 * pi * u) / (2 * pi));
    pose.tilt = RL.tilt * tiltK;
    // The placement: the centre of mass over the box, the lowest surface point on the ground.
    Pose standing;
    standing.joints = base;
    standing.yawDeg = yaw;
    const Solved tplR = solve(body, grounded(body, standing, in.x, in.y, fo), fo);
    const Vec3 comT = tplR.centreOfMass;
    Solved r = solve(body, pose, fo);
    // Coming round, the free feet turn flat to the ground they are about to stand on.
    const double wFlat = smoothstep((u - RL.flatFrom[0]) / (RL.flatFrom[1] - RL.flatFrom[0]));
    if (wFlat > 0) {
        for (const Side s : sides) {
            if (!st.pin[index(s)]) {
                const Bone foot = sided(FootR, s);
                pose.setRotation(foot, math::slerp(r.bones[foot].local,
                                                   math::conjugate(r.bones[sided(ShankR, s)].rotation) *
                                                       tplR.bones[foot].rotation,
                                                   wFlat));
            }
        }
        r = solve(body, pose, fo);
    }
    const auto place = [&] {
        pose.root = {comT.x - (r.centreOfMass.x - pose.root.x), pose.root.y,
                     comT.z - (r.centreOfMass.z - pose.root.z)};
        r = solve(body, pose, fo);
        // (no ground in reach under any of her, past a ledge's edge: she rolls at the box's height)
        const double pen = detail::groundPen(body, r, in.ground, in.y, false);
        pose.root.y -= std::isfinite(pen) ? pen : detail::groundPen(body, r, std::nullopt, in.y, false);
        r = solve(body, pose, fo);
    };
    place();
    // What the hands hold out of the ground by the wrists, then placed again: a fist may have been the
    // support.
    const auto& attachments = body.skeleton().attachments();
    for (std::size_t i = 0; i < attachments.size(); ++i) {
        detail::propClear(body, tuning, r, pose, in.ground, in.y, static_cast<int>(i), st.prop[i], dt,
                          std::nullopt, false);
    }
    r = solve(body, pose, fo);
    place();
    // From the last pose: its pelvis over the box fades into this one's (off a slope's top, in the air,
    // either way; else only up - nothing under it to go into), over the limbs' entry time.
    if (st.prevRel) {
        st.carry = math::Vec2{st.prevRel->x - (pose.root.x - in.x), st.prevRel->y - (pose.root.y - in.y)};
        st.prevRel.reset();
    }
    if (st.carry) {
        const double e = std::exp(-t / std::max(0.08, st.enterSeconds / 2));
        pose.root.x += st.carry->x * e;
        pose.root.y += in.air ? st.carry->y * e : std::min(0.0, st.carry->y * e);
    }
    r = solve(body, pose, fo);
    // THE FEET: pinned while the legs reach them (until the dive), set down again when the soles come round.
    const double dir = std::cos(yaw * pi / 180) >= 0 ? 1 : -1;
    const auto gr = [&](double xx) {
        const std::optional<double> g = in.ground ? (*in.ground)(xx, in.y) : std::optional<double>(in.y);
        return g ? *g : in.y;
    };
    const auto below = [&](const Solved& rr, Point p) { return rr.points[p].y - gr(rr.points[p].x); };
    // A foot's pitch about her lateral axis (rad, + toes up) against the flat standing foot's; rot(a) turns
    // a world vector by it.
    const Quat Rb = tplR.worldRotation;
    const auto rot = [&](double a) { return Rb * math::rotZ(a) * math::conjugate(Rb); };
    const auto pitchOf = [&](const Solved& rr, Side s) {
        const Vec3 h = rr.points[sided(HeelR, s)];
        const Vec3 b = rr.points[sided(BallR, s)];
        return -std::atan2(b.y - h.y, std::abs(b.x - h.x));
    };
    const auto pinAt = [&](Side s, bool late) {
        const Vec3 mtp = r.bones[sided(FootR, s)].end;
        st.pin[index(s)] = RollPin{
            {mtp.x, mtp.y - below(r, sided(BallR, s)), mtp.z}, pitchOf(r, s) - pitchOf(tplR, s), t, late};
    };
    std::array<bool, 2> relNow{};
    const auto release = [&](Side s) {
        const std::size_t i = index(s);
        relNow[i] = true;
        st.released[i] = RollRelease{t, st.pinnedLeg[i] ? *st.pinnedLeg[i] : legOf(pose.joints, s)};
        st.pin[i].reset();
        for (std::size_t p = 0; p < legBones.size(); ++p) {
            pose.joints[sided(legBones[p], s)] = legPart(st.released[i]->from, p);
        }
    };
    std::array<bool, 2> pinned{};
    std::array<Vec3, 2> pole{};
    for (const Side s : sides) {
        const std::size_t i = index(s);
        const double sole =
            std::max({below(r, sided(HeelR, s)), below(r, sided(BallR, s)), below(r, sided(TipR, s))});
        if (!st.pin[i] && !st.released[i] && u < RL.pinUntil && sole > -1.5 * S && !in.air) {
            pinAt(s, false);
        }
        if (!st.pin[i] && u >= RL.repinFrom && sole > -0.5 * S &&
            (!st.released[i] || t - st.released[i]->t0 > RL.release)) {
            pinAt(s, true);
            st.released[i].reset();
        }
        const rig::Bone& sh = body.bone(sided(ShankR, s));
        const double reach = (math::length(sh.at) + math::length(sh.to)) * S;
        if (st.pin[i] &&
            ((!st.pin[i]->late && u >= RL.pinUntil) ||
             (t - st.pin[i]->t0 > 0.05 && st.feet &&
              math::length((*st.feet)[i] - r.bones[sided(ThighR, s)].start) > RL.stretch * reach))) {
            release(s);
        }
        if (!st.pin[i]) {
            continue;
        }
        pinned[i] = true;
        pole[i] = r.bones[sided(ShankR, s)].start - r.bones[sided(ThighR, s)].start;
    }
    // A PINNED FOOT turns about its ball joint (the MTP), which stays put: from the pitch it landed with
    // down to flat in 0.1 s (the heel comes down after the forefoot), and further up only as far as the
    // ankle cannot dorsiflex (the heel rises in the deep crouch); the toes stay flat on the ground.
    std::array<double, 2> aDes{};
    std::array<rig::JointParams, 2> toes0{};
    for (const Side s : sides) {
        const std::size_t i = index(s);
        if (pinned[i]) {
            aDes[i] = st.pin[i]->pitch0 * (1 - smoothstep((t - st.pin[i]->t0) / 0.1));
            toes0[i] = pose.joints[sided(ToesR, s)];
        }
    }
    const auto setFoot = [&](Side s, double a) {
        const std::size_t i = index(s);
        const Bone foot = sided(FootR, s);
        const Quat Rf = rot(a) * tplR.bones[foot].rotation;
        const Vec3 ank = math::madd(st.pin[i]->ball, math::rotate(Rf, body.bone(foot).to), -S);
        const rig::LimbRotations ik =
            rig::twoBone(body.skeleton(), r, sided(ThighR, s), sided(ShankR, s), ank, pole[i], 1);
        pose.setRotation(sided(ThighR, s), ik.upper);
        pose.setRotation(sided(ShankR, s), ik.lower);
        pose.setRotation(foot, math::conjugate(r.bones[Pelvis].rotation * ik.upper * ik.lower) * Rf);
        pose.joints[sided(ToesR, s)] = {toes0[i].x - a * 180 / pi, toes0[i].y, toes0[i].z};
    };
    const auto devOf = [&](const Solved& rr, Side s) {
        return math::length(rr.bones[sided(FootR, s)].end - st.pin[index(s)]->ball) / S;
    };
    const double TOL = 0.5;
    const double STEP = 6 * pi / 180;
    Solved r2 = r;
    if (pinned[0] || pinned[1]) {
        // The heel no higher than it must: from the wanted pitch up in 6 deg steps to the first that holds
        // the MTP, then halved; none within 60 deg - the leg cannot reach: the foot lets go.
        std::array<double, 2> ok{};
        std::array<std::optional<double>, 2> bad{};
        std::array<bool, 2> todo = pinned;
        for (int step = 0; step <= 10 && (todo[0] || todo[1]); step++) {
            for (const Side s : sides) {
                if (todo[index(s)]) {
                    setFoot(s, aDes[index(s)] - step * STEP);
                }
            }
            r2 = solve(body, pose, fo);
            for (const Side s : sides) {
                const std::size_t i = index(s);
                if (!todo[i]) {
                    continue;
                }
                if (devOf(r2, s) <= TOL) {
                    ok[i] = aDes[i] - step * STEP;
                    todo[i] = false;
                } else {
                    bad[i] = aDes[i] - step * STEP;
                }
            }
        }
        for (const Side s : sides) {
            if (todo[index(s)]) {
                release(s);
                pinned[index(s)] = false;
            }
        }
        std::array<bool, 2> refine{};
        for (const std::size_t i : {std::size_t{0}, std::size_t{1}}) {
            refine[i] = pinned[i] && bad[i] && ok[i] < aDes[i];
        }
        for (int it = 0; it < 4 && (refine[0] || refine[1]); it++) {
            for (const Side s : sides) {
                if (refine[index(s)]) {
                    setFoot(s, (ok[index(s)] + *bad[index(s)]) / 2);
                }
            }
            r2 = solve(body, pose, fo);
            for (const Side s : sides) {
                const std::size_t i = index(s);
                if (!refine[i]) {
                    continue;
                }
                const double m = (ok[i] + *bad[i]) / 2;
                if (devOf(r2, s) <= TOL) {
                    ok[i] = m;
                } else {
                    bad[i] = m;
                }
            }
        }
        for (const Side s : sides) {
            if (pinned[index(s)]) {
                setFoot(s, ok[index(s)]);
            }
        }
    }
    if (pinned[0] || pinned[1] || relNow[0] || relNow[1]) {
        // A released foot: its rotations out, its joint parameters were set where the IK had it.
        for (const Side s : sides) {
            if (relNow[index(s)]) {
                pose.clearRotation(sided(ThighR, s));
                pose.clearRotation(sided(ShankR, s));
                pose.clearRotation(sided(FootR, s));
            }
        }
        r2 = solve(body, pose, fo);
    }
    std::array<Vec3, 2> feet{};
    for (const Side s : sides) {
        const std::size_t i = index(s);
        if (st.pin[i]) {
            st.pinnedLeg[i] =
                RollLeg{rig::quatToParams(body.bone(sided(ThighR, s)), pose.rotations[sided(ThighR, s)]),
                        rig::quatToParams(body.bone(sided(ShankR, s)), pose.rotations[sided(ShankR, s)]),
                        rig::quatToParams(body.bone(sided(FootR, s)), pose.rotations[sided(FootR, s)]),
                        pose.joints[sided(ToesR, s)]};
        }
        feet[i] = r2.bones[sided(ShankR, s)].end;
    }
    st.feet = feet;
    st.dir = dir;
    st.params = {u, T, pose.spin, {st.pin[0].has_value(), st.pin[1].has_value()}};
    if (u >= 1) {
        st.done = true;
    }
    return pose;
}

} // namespace prkos::biped
