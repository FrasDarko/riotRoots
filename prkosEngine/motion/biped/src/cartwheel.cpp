#include "prkos/motion/biped/cartwheel.hpp"

#include "common.hpp"
#include "landingPrediction.hpp"
#include "limbs.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/math/quaternion.hpp"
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
constexpr double infinity = std::numeric_limits<double>::infinity();

std::array<double, 4> mix(const std::array<double, 4>& a, const std::array<double, 4>& b, double k) {
    std::array<double, 4> o{};
    for (std::size_t i = 0; i < 4; ++i) {
        o[i] = a[i] + (b[i] - a[i]) * k;
    }
    return o;
}

/// The bones blended from the take-off pose: the limbs, the trunk, then the rest (`LIMB`, `TRUNK`,
/// `CART_REST`).
template <typename F> void forEachBlendedBone(const Tuning& tuning, F&& f) {
    for (const Bone b : tuning.limb) {
        f(b);
    }
    for (const Bone b : tuning.trunk) {
        f(b);
    }
    for (const Bone b : tuning.cartRest) {
        f(b);
    }
}

} // namespace

void cartStart(const Body& body, const Tuning& tuning, CartwheelState& st, const CartwheelStartInput& in) {
    st = CartwheelState{};
    st.dir = in.dir < 0 ? -1 : 1;
    // Backward off a wall: the yaw from the one facing it to the one facing the way she flies.
    st.back = in.back;
    st.yaw0 = in.yawDeg;
    st.yaw1 = st.dir > 0 ? 0 : -180;
    st.wallSeconds = in.wallSeconds;
    // The foot ahead pushes off, the one behind kicks; off a wall the higher foot leads over the top, the
    // lower pushes.
    Side lead = Side::Left;
    const std::optional<Pose>& pp = in.prevPose;
    if (pp) {
        const Solved rp = solve(body, *pp, {});
        const Vec3 aR = rp.bones[ShankR].end;
        const Vec3 aL = rp.bones[ShankL].end;
        lead = st.back                      ? (aR.y < aL.y ? Side::Right : Side::Left)
               : (aR.x - aL.x) * st.dir > 0 ? Side::Right
                                            : Side::Left;
    }
    st.lead = lead;
    st.kick = other(lead);
    // The pelvis too: the run's lean is a third in it.
    if (pp) {
        forEachBlendedBone(tuning, [&](Bone id) {
            st.from[id] =
                pp->hasRotation(id) ? rig::quatToParams(body.bone(id), pp->rotations[id]) : pp->joints[id];
        });
    }
    if (pp && in.prevY) {
        st.prevRel = math::Vec2{pp->root.x - in.prevX.value_or(std::numeric_limits<double>::quiet_NaN()),
                                pp->root.y - *in.prevY};
    }
}

Pose cartwheel(const Body& body, const Tuning& tuning, CartwheelState& st, const CartwheelInput& in) {
    const Tuning::Cart& C = tuning.cart;
    const Tuning::Wall& WL = tuning.wall;
    const double S = body.unitsPerCm();
    const SolveOptions fo{.cheat = in.cheat};
    const std::array<rig::JointParams, rig::maxBones> base = in.base ? *in.base : namedPose("stand");
    const double dt = in.dtSeconds;
    st.tSeconds += dt;
    const double t = st.tSeconds;
    // The kick foot's contact: the box on the ground again - once the drawn box is down too, or a step later.
    st.groundSeconds = in.onGround ? st.groundSeconds + dt : 0;
    const bool contact = in.onGround && t > 0.05 && (in.lag <= 0.5 * S || st.groundSeconds > 0.012);
    // The turn's progress s (0..1): at the rate that would end it t2 after the predicted contact (filtered,
    // counting down meanwhile), or by tMax, or by the wall across.
    double tl = 0;
    if (!contact) {
        const std::optional<detail::PredictedLanding> land =
            detail::predictLanding({in.x, in.y, in.vx, in.vy, in.g, in.maxFall,
                                    in.halfWidth ? *in.halfWidth : 8, in.ground, in.vyPath});
        const double raw = land ? land->t : 0.4;
        const double tc = std::max(0.0, (st.landSeconds ? *st.landSeconds : raw) - dt);
        st.landSeconds = !st.landSeconds || !(dt > 0) ? raw : tc + (raw - tc) * (1 - std::exp(-dt / 0.08));
        tl = *st.landSeconds;
        const double tPlan = std::min(
            {tl, std::max(0.0, C.tMax - t), st.wallSeconds ? std::max(0.0, *st.wallSeconds - t) : infinity});
        st.s += (1 - st.s) * std::min(1.0, dt / std::max(dt, tPlan + C.t2));
    }
    const double s = st.s;
    const double wIn = smoothstep(t / 0.08);
    const double wStar = smoothstep(t / C.tStar);
    // The legs reach for the landing: not before the split.
    const double wLand = contact ? 1 : wStar * smoothstep((C.land[0] - tl) / (C.land[0] - C.land[1]));
    std::array<rig::JointParams, rig::maxBones> j = base;
    std::array<rig::JointParams, rig::maxBones> cur{};
    const Tuning::Cart::Legs& L = C.legs;
    for (const Side sd : sides) {
        const bool kick = sd == st.kick;
        // Off a wall: the lead stays up, the other pushes off the wall extended and goes on behind.
        std::array<double, 4> lg = st.back ? (kick ? mix(L.push, L.back, wStar) : L.lead)
                                   : kick  ? mix(L.kick, L.back, wStar)
                                           : mix(L.push, L.lead, wStar);
        lg = mix(lg, kick ? L.landKick : L.landLead, wLand);
        const std::array<double, 4>& am = C.arms[index(sd)];
        cur[sided(ThighR, sd)] = {lg[0], lg[1], 0};
        cur[sided(ShankR, sd)] = {lg[2], 0, 0};
        cur[sided(FootR, sd)] = {lg[3], 0, 0};
        cur[sided(UpperarmR, sd)] = {am[0], am[1], am[2]};
        cur[sided(ForearmR, sd)] = {am[3], 0, base[sided(ForearmR, sd)].z};
    }
    // The arch: in with the split, mostly out as the kick leg reaches down.
    const double wArch = wStar * (1 - 0.7 * wLand);
    const std::array<Bone, 3> arched{Spine1, Spine2, Neck};
    for (std::size_t i = 0; i < arched.size(); ++i) {
        rig::JointParams v = base[arched[i]];
        v.x += C.arch[i] * wArch;
        j[arched[i]] = v;
    }
    for (const Bone id : tuning.limb) {
        const std::optional<rig::JointParams>& f = st.from[id];
        j[id] = f && wIn < 1 ? math::lerp(*f, cur[id], wIn) : cur[id];
    }
    const auto blendIn = [&](Bone id) {
        const std::optional<rig::JointParams>& f = st.from[id];
        if (f && wIn < 1) {
            j[id] = math::lerp(*f, j[id], wIn);
        }
    };
    for (const Bone id : tuning.trunk) {
        blendIn(id);
    }
    for (const Bone id : tuning.cartRest) {
        blendIn(id);
    }
    // Landing: the pelvis and the trunk back to the take-off's (off a wall: to the standing one's); the
    // pelvis's lean carries the legs, as much more hip flexion keeps them where the schedule has them.
    if (wLand > 0) {
        for (const Bone id : {Pelvis, Spine1, Spine2, Spine3}) {
            const std::optional<rig::JointParams> f = st.back ? std::optional(base[id]) : st.from[id];
            if (!f) {
                continue;
            }
            const double before = j[id].x;
            j[id] = math::lerp(j[id], *f, wLand);
            if (id == Pelvis) {
                for (const Side sd : sides) {
                    j[sided(ThighR, sd)].x += j[Pelvis].x - before;
                }
            }
        }
    }
    // The turn forward about the lateral axis (spin, - forward), in the profile; off a wall backward from the
    // yaw facing it, in the picture's plane, the half twist at its top.
    const double th = 2 * pi * (s - std::sin(2 * pi * s) / (2 * pi));
    const std::array<double, 2>& tw = C.twist;
    const double yaw =
        st.back ? st.yaw0 + (st.yaw1 - st.yaw0) * smoothstep((s - tw[0]) / (tw[1] - tw[0])) : in.yawDeg;
    Pose pose;
    pose.joints = j;
    pose.yawDeg = yaw;
    pose.root = {0, 0, 0};
    if (st.back) {
        pose.spin = 0;
        pose.wspin = th * std::cos(st.yaw0 * pi / 180);
    } else {
        pose.spin = -th;
    }
    st.yawDeg = yaw;
    // The centre of mass where the standing body's is over the box (as in the air), out of the ground.
    Pose standing;
    standing.joints = base;
    standing.yawDeg = yaw;
    const Solved tplR = solve(body, grounded(body, standing, in.x, in.y, fo), fo);
    const Vec3 comT = tplR.centreOfMass;
    Solved r = solve(body, pose, fo);
    const auto place = [&] {
        pose.root = pose.root + (comT - r.centreOfMass);
        r = solve(body, pose, fo);
        const double pen = in.ground ? detail::groundPen(body, r, in.ground, in.y, false) : 0;
        if (pen > 0) {
            pose.root.y -= pen;
            r = solve(body, pose, fo);
        }
    };
    place();
    const auto& attachments = body.skeleton().attachments();
    for (std::size_t i = 0; i < attachments.size(); ++i) {
        detail::propClear(body, tuning, r, pose, in.ground, in.y, static_cast<int>(i), st.prop[i], dt,
                          std::nullopt, false);
    }
    r = solve(body, pose, fo);
    place();
    // From the pose on the ground: its pelvis over the box fades into this one's in ~0.08 s.
    if (st.prevRel) {
        st.carry = math::Vec2{st.prevRel->x - (pose.root.x - in.x), st.prevRel->y - (pose.root.y - in.y)};
        st.prevRel.reset();
    }
    if (st.carry) {
        const double e = std::exp(-t / 0.08);
        pose.root.x += st.carry->x * e;
        pose.root.y += st.carry->y * e;
        r = solve(body, pose, fo);
    }
    // The kick foot flat on the ground for the landing, as the next generator stands it: the ankle's angle
    // by the secant, heel and ball at the ground's slope between them (followed in ~0.05 s). A step between
    // heel and ball steeper than a foothold's maxSlope is no slope to stand on: the sole rests on the
    // higher side, at its surface's slope.
    const Bone kickFoot = sided(FootR, st.kick);
    if (wLand > 0) {
        const auto g = [&](double xx) {
            return in.ground ? (*in.ground)(xx, in.y) : std::optional<double>{};
        };
        const double mx = std::tan(tuning.gait.foothold.maxSlope * pi / 180);
        const auto slopeK = [&]() -> double {
            const Vec3 h = r.points[sided(HeelR, st.kick)];
            const Vec3 bl = r.points[sided(BallR, st.kick)];
            const std::optional<double> gh = g(h.x);
            const std::optional<double> gb = g(bl.x);
            const double dx = bl.x - h.x;
            if (!gh || !gb || std::abs(dx) < 1e-3) {
                return 0;
            }
            const double kk = (*gb - *gh) / dx;
            if (std::abs(kk) <= mx) {
                return kk;
            }
            const double hi = *gh < *gb ? h.x : bl.x;
            const double sg = (*gh < *gb ? -1 : 1) * (dx > 0 ? 1 : -1);
            const std::optional<double> g1 = g(hi + sg * 6 * S);
            const double k1 = !g1 ? 0 : (*g1 - std::min(*gh, *gb)) / (sg * 6 * S);
            return std::abs(k1) <= mx ? k1 : 0;
        };
        const double kT = slopeK();
        st.footSlope = !st.footSlope || !(dt > 0)
                           ? kT
                           : *st.footSlope + (kT - *st.footSlope) * (1 - std::exp(-dt / 0.05));
        const auto err = [&] {
            const Vec3 h = r.points[sided(HeelR, st.kick)];
            const Vec3 bl = r.points[sided(BallR, st.kick)];
            return (bl.y - h.y) - *st.footSlope * (bl.x - h.x);
        };
        const auto setAnkle = [&](double a) {
            pose.joints[kickFoot].x = a;
            r = solve(body, pose, fo);
        };
        const double a0 = pose.joints[kickFoot].x;
        double a = a0;
        double e = err();
        // A step is taken only if it brings heel and ball nearer their line.
        for (int it = 0; it < 3 && std::abs(e) > 0.1 * S; it++) {
            setAnkle(a + 8);
            const double kk = (err() - e) / 8;
            if (!(std::abs(kk) > 1e-6)) {
                setAnkle(a);
                break;
            }
            const double an =
                std::max(a0 - 70, std::min(a0 + 70, a - std::max(-30.0, std::min(30.0, e / kk))));
            setAnkle(an);
            const double en = err();
            if (!(std::abs(en) < std::abs(e))) {
                setAnkle(a);
                break;
            }
            a = an;
            e = en;
        }
        setAnkle(a0 + (a - a0) * wLand);
    } else {
        st.footSlope.reset();
    }
    // The kick foot reaches the box's bottom for the landing - the body down onto it, at most `reach`.
    if (wLand > 0) {
        const double gp =
            in.y - std::max({r.points[sided(HeelR, st.kick)].y, r.points[sided(BallR, st.kick)].y,
                             r.points[sided(TipR, st.kick)].y});
        if (gp > 0) {
            pose.root.y += std::min(gp, C.reach * S) * wLand;
            r = solve(body, pose, fo);
        }
    }
    // A wall ahead: as it nears (the box's side over its speed toward it), the shoe tips from where the
    // aerial has them to their places on it as the wall slide has them, always on its open side, by the same
    // IK (the knees out of it). All of it eases out: the weight follows its target in ~0.05 s, a foot's place
    // on the wall is kept where its height passes the wall's top, a tip held out of a wall lets go in ~0.05
    // s.
    const double relax = 1 - std::exp(-(dt > 0 ? dt : 0) / 0.05);
    const auto push = [&](double ws, Side sd, double need) {
        double& kept = st.push[ws > 0 ? 0 : 1][index(sd)];
        const double v = std::max(need, kept * (1 - relax));
        kept = v;
        return v;
    };
    double wWall = 0;
    if (in.wall && in.wall->surface) {
        const double ws = in.wall->side;
        const WallQuery& sf = *in.wall->surface;
        // The wall's nearest point at the pelvis's, the knees' or the tips' height.
        const std::array<double, 5> ys{r.bones[Pelvis].start.y, r.bones[ThighR].end.y, r.bones[ThighL].end.y,
                                       r.points[TipR].y, r.points[TipL].y};
        double near = infinity;
        bool any = false;
        for (const double yy : ys) {
            const std::optional<double> v = sf(yy);
            if (v) {
                near = any ? std::min(near, (*v - in.x) * ws) : (*v - in.x) * ws;
                any = true;
            }
        }
        const double gap = near - ((in.halfWidth ? *in.halfWidth : 0) + 1);
        const double twall = gap <= 0.5 ? 0 : in.vx * ws > 1 ? gap / std::abs(in.vx) : infinity;
        const double wT = wStar * smoothstep((C.land[0] - twall) / (C.land[0] - C.land[1]));
        st.wallWeight = !st.wallWeight || !(dt > 0) ? wT : *st.wallWeight + (wT - *st.wallWeight) * relax;
        wWall = *st.wallWeight;
        if (wWall < 1e-3) {
            wWall = 0;
        }
        if (wWall > 0) {
            const auto depth = [&](Vec3 pt, double radiusCm) {
                const std::optional<double> sx = sf(pt.y);
                return !sx ? -1e9 : radiusCm - (*sx - pt.x) * ws / S;
            };
            // The foot turned in the picture's plane toward the wall slide's pitch by w - by less as it
            // points at the viewer: its pitch seen from the side means nothing there.
            const auto toWallPitch = [&](Side sd, double w) {
                const Quat Rf = r.bones[sided(FootR, sd)].rotation;
                const Vec3 v = math::rotate(Rf, body.bone(sided(FootR, sd)).to);
                const double kP = smoothstep((std::hypot(v.x, v.y) / math::length(v) - 0.3) / 0.4);
                const double dP =
                    (WL.pitch - (detail::footPitch(body, Rf, sd, ws) -
                                 detail::footPitch(body, tplR.bones[sided(FootR, sd)].rotation, sd, ws))) *
                    w * kP;
                const double sg = detail::footPitch(body, math::rotZ(0.01) * Rf, sd, ws) >
                                          detail::footPitch(body, Rf, sd, ws)
                                      ? 1
                                      : -1;
                return std::abs(dP) > 1e-4 ? math::rotZ(sg * dP * pi / 180) * Rf : Rf;
            };
            // Which foot goes higher: the wall slide's rule, on the standing body.
            const auto hipGap = [&](Side sd) {
                const Vec3 p = tplR.bones[sided(ThighR, sd)].start;
                const std::optional<double> sx = sf(p.y);
                return !sx ? 0 : (*sx - p.x) * ws;
            };
            const Side hi = hipGap(Side::Right) >= hipGap(Side::Left) ? Side::Right : Side::Left;
            for (const Side sd : sides) {
                const std::size_t i = index(sd);
                const Vec3 tip = r.points[sided(TipR, sd)];
                const double yT = in.y - WL.feet[sd == hi ? 0 : 1] * S;
                const std::optional<double> sx0 = sf(yT);
                if (sx0) {
                    st.wallX[i] = sx0;
                }
                if (!st.wallX[i]) {
                    continue;
                }
                const double sx = *st.wallX[i];
                Vec3 T{tip.x + (sx - ws * WL.off * S - tip.x) * wWall, tip.y + (yT - tip.y) * wWall, tip.z};
                const std::optional<double> lim = sf(T.y);
                T.x -= ws * push(ws, sd, lim ? std::max(0.0, (T.x - (*lim - ws * WL.off * S)) * ws) : 0);
                const double tz = pose.joints[sided(ToesR, sd)].x;
                pose.joints[sided(ToesR, sd)] = {tz + (WL.toes - tz) * wWall, 0, 0};
                const detail::LegToTip o{.solve = fo,
                                         .side = ws,
                                         .footWorld = toWallPitch(sd, wWall),
                                         .templateFoot = tplR.bones[sided(FootR, sd)].rotation,
                                         .out = WL.knee,
                                         .into = {ws, 0, 0},
                                         .pole0 = detail::kneeDirection(r, sd),
                                         .w = wWall};
                detail::legToTip(body, r, pose, sd, T, o, depth);
            }
            r = solve(body, pose, fo);
        }
    }
    // And out of a wall at either side - the one she leaves too: a shoe tip past its surface held on it by
    // the same IK, the knee's plane and the foot's pitch its own.
    for (int w = 0; w < 2; ++w) {
        const std::optional<CartwheelWall>& W2 = w == 0 ? in.wall : in.wallBack;
        if (!W2 || !W2->surface || (w == 0 && wWall > 0)) {
            continue;
        }
        const double ws = W2->side;
        const WallQuery& sf = *W2->surface;
        bool moved = false;
        const auto depth = [&](Vec3 pt, double radiusCm) {
            const std::optional<double> sx = sf(pt.y);
            return !sx ? -1e9 : radiusCm - (*sx - pt.x) * ws / S;
        };
        for (const Side sd : sides) {
            const Vec3 tip = r.points[sided(TipR, sd)];
            const std::optional<double> lim = sf(tip.y);
            const double pu = push(ws, sd, lim ? std::max(0.0, (tip.x - (*lim - ws * WL.off * S)) * ws) : 0);
            if (pu < 0.01 * S) {
                continue;
            }
            const double lo = tip.x - ws * pu;
            const detail::LegToTip o{.solve = fo,
                                     .side = ws,
                                     .footWorld = r.bones[sided(FootR, sd)].rotation,
                                     .out = WL.knee,
                                     .into = {ws, 0, 0},
                                     .pole0 = detail::kneeDirection(r, sd),
                                     .w = 0};
            detail::legToTip(body, r, pose, sd, {lo, tip.y, tip.z}, o, depth);
            moved = true;
        }
        if (moved) {
            r = solve(body, pose, fo);
        }
    }
    st.feet = std::array<Vec3, 2>{r.bones[ShankR].end, r.bones[ShankL].end};
    st.params = {s, tl, contact, wWall};
    // The turn done in the air: the air's fall takes over only with the landing at least air.tLand[0] away.
    if (contact || (!in.onGround && s >= 0.99 && tl > tuning.air.tLand[0])) {
        st.done = true;
    }
    return pose;
}

} // namespace prkos::biped
