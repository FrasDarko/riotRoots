#include "prkos/motion/biped/bat.hpp"

#include "common.hpp"
#include "limbs.hpp"
#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <utility>

namespace prkos::biped {

using math::Quat;
using math::Vec3;

namespace {

const rig::AttachmentSpec& batSpec(const Body& body) {
    const int bat = body.attachment("bat");
    assert(bat >= 0);
    return body.skeleton().attachments()[static_cast<std::size_t>(bat)].spec;
}

double clamp01(double v) {
    return std::max(0.0, std::min(1.0, v));
}

/// The distance from p to the segment a-b.
double segmentDistance(Vec3 p, Vec3 a, Vec3 b) {
    const Vec3 ab = b - a;
    const double t = clamp01(math::dot(p - a, ab) / math::dot(ab, ab));
    return math::length(p - math::madd(a, ab, t));
}

} // namespace

Vec3 batGrip(const Body& body, const Tuning& tuning, double k, double addDeg) {
    const Vec3 d = batSpec(body).direction;
    const double a = (tuning.gait.batLow.regrip * k + addDeg) * 3.14159265358979323846 / 180;
    const double c = std::cos(a);
    const double s = std::sin(a);
    return {c * d.x - s * d.y, s * d.x + c * d.y, d.z};
}

double gripStep(double current, double target, double dtSeconds) {
    const double step = std::max(0.0, dtSeconds) / 0.25;
    return current + std::max(-step, std::min(step, target - current));
}

BatClearance batClear(const Body& body, const Tuning& tuning, Pose& pose, const SolveOptions& options) {
    const double unitsPerCm = body.unitsPerCm();
    const std::size_t bat = static_cast<std::size_t>(body.attachment("bat"));
    const auto gap = [&] {
        const Solved r = solve(body, pose, options);
        const rig::AttachmentState& b = r.attachments[bat];
        return segmentDistance(r.points[HeadCentre], b.start, b.end) / unitsPerCm - tuning.batClear;
    };
    if (gap() >= 0) {
        return BatClearance::Clear;
    }
    const Vec3 h0 = pose.joints[HandR];
    const Vec3 f0 = pose.joints[ForearmR];
    const double devMin = -30;
    const auto setDeviation = [&](double d) { pose.joints[HandR] = {h0.x, d, h0.z}; };
    const auto setElbow = [&](double e) { pose.joints[ForearmR] = {f0.x - e, f0.y, f0.z}; };
    // Bisection between a value that does not clear and one that does; the clearing end is kept.
    const auto bisect = [&](auto set, double a, double b) {
        double lo = a;
        double hi = b;
        for (int k = 0; k < 14; ++k) {
            const double m = (lo + hi) / 2;
            set(m);
            if (gap() >= 0) {
                hi = m;
            } else {
                lo = m;
            }
        }
        set(hi);
        return hi;
    };
    if (h0.y > devMin) {
        setDeviation(devMin);
        if (gap() >= 0) {
            bisect(setDeviation, h0.y, devMin);
            return BatClearance::Wrist;
        }
    }
    setElbow(40);
    if (gap() < 0) {
        return BatClearance::Elbow;
    }
    bisect(setElbow, 0, 40);
    return BatClearance::Elbow;
}

void batAim(const Body& body, const Tuning& tuning, Pose& pose, const SolveOptions& options,
            BatAimState& state, const BatAimInput& input) {
    const Tuning::Gait::BatLow& low = tuning.gait.batLow;
    assert(low.aim.has_value());
    const std::array<double, 2> aim = *low.aim;
    const rig::AttachmentSpec& pr = batSpec(body);
    const std::size_t bat = static_cast<std::size_t>(body.attachment("bat"));
    const rig::Bone& hb = body.bone(HandR);
    const rig::Bone& fb = body.bone(ForearmR);
    const double unitsPerCm = body.unitsPerCm();
    const double dt = input.dtSeconds;
    const double k = input.k;

    // The aim: from the carried direction to the barrel hung down and forward, by k.
    const Solved r = solve(body, pose, options);
    const Quat upperarm = r.bones[UpperarmR].rotation;
    const double outSign = r.bones[UpperarmR].start.z - r.bones[UpperarmL].start.z;
    const double out = outSign > 0 ? 1 : outSign < 0 ? -1 : 1;
    const Vec3 gd = batGrip(body, tuning, k);
    const Vec3 t1 = math::normalized(Vec3{-input.dir * aim[0], 1, out * aim[1]});
    const rig::AttachmentState& bt = r.attachments[bat];
    const Vec3 target = math::normalized(math::lerp(math::normalized(bt.end - bt.start), t1, k));
    const Vec3 hp = r.bones[HandR].start;
    const Vec3 hc = r.points[HeadCentre];
    const double shearX = input.projection ? input.projection->shearX : 0;
    const double shearY = input.projection ? input.projection->shearY : 0.4;
    const auto picture = [&](Vec3 v) { return Vec3{v.x + shearX * v.z, v.y - shearY * v.z, 0}; };

    // How far the bat is in the legs (cm: the deepest of 6 points along it in the thighs' and shanks'
    // capsules), and the barrel's end off the ground in the picture - the projection draws a point behind
    // lower: a soft push from 12 cm, a hard one from 4.
    const LimbRadii& radii = body.spec().radii;
    std::array<std::pair<std::pair<Vec3, Vec3>, double>, 4> legs{};
    for (const Side s : sides) {
        const rig::BoneState& thigh = r.bones[sided(ThighR, s)];
        const rig::BoneState& shank = r.bones[sided(ShankR, s)];
        legs[2 * index(s)] = {{thigh.start, thigh.end}, radii.thigh[0]};
        legs[2 * index(s) + 1] = {{shank.start, shank.end}, radii.shank[0]};
    }
    const auto legIn = [&](Quat rh) {
        const Vec3 dr = math::normalized(math::rotate(rh, gd));
        const Vec3 a0 =
            math::madd(math::madd(hp, math::rotate(rh, pr.grip), unitsPerCm), dr, -pr.gripAtCm * unitsPerCm);
        double m = 0;
        for (int i = 0; i <= 5; ++i) {
            const Vec3 u = math::madd(a0, dr, pr.lengthCm * unitsPerCm * i / 5);
            for (const auto& [segment, radius] : legs) {
                const Vec3 d = segment.second - segment.first;
                const double t = clamp01(math::dot(u - segment.first, d) / math::dot(d, d));
                m = std::max(m, radius + 3 - math::length(u - math::madd(segment.first, d, t)) / unitsPerCm);
            }
        }
        const Vec3 e = math::madd(a0, dr, pr.lengthCm * unitsPerCm);
        const std::optional<double> gy = input.groundAt ? (*input.groundAt)(e.x) : std::nullopt;
        if (gy) {
            const double dz = (picture(e).y - *gy) / unitsPerCm;
            m = std::max({m, (dz + 12) / 3, (dz + 4) * 1.5});
        }
        return m;
    };
    // The bat's axis from the head's centre (cm), in 3D and in the picture.
    const auto headGap = [&](Quat rh) {
        const Vec3 dr = math::normalized(math::rotate(rh, gd));
        const Vec3 a =
            math::madd(math::madd(hp, math::rotate(rh, pr.grip), unitsPerCm), dr, -pr.gripAtCm * unitsPerCm);
        const Vec3 ab = dr * (pr.lengthCm * unitsPerCm);
        const double t = clamp01(math::dot(hc - a, ab) / math::dot(ab, ab));
        const double d3 = math::length(hc - math::madd(a, ab, t)) / unitsPerCm;
        const Vec3 pa = picture(a);
        const Vec3 pab = picture(a + ab) - pa;
        const Vec3 ph = picture(hc);
        const double t2 = clamp01(math::dot(ph - pa, pab) / std::max(1e-12, math::dot(pab, pab)));
        return std::min(d3, math::length(ph - math::madd(pa, pab, t2)) / unitsPerCm);
    };

    // The search box: the joints' ranges within rate x dt of the last answer.
    const Vec3 h0 = pose.joints[HandR];
    const Vec3 f0 = pose.joints[ForearmR];
    const rig::Dof& hd = *hb.dof;
    const rig::Dof& fd = *fb.dof;
    const WristAngles ref = state.aim ? *state.aim : WristAngles{h0.x, h0.y, f0.z};
    const double limit = state.aim && dt > 0 ? low.rate * dt : 360;
    // Values in the prototype's key order: f, d, w.
    const std::array<std::array<double, 2>, 3> box{
        {{std::max(hd.a.minDeg, ref.f - limit), std::min(hd.a.maxDeg, ref.f + limit)},
         {std::max(hd.b.minDeg, ref.d - limit), std::min(hd.b.maxDeg, ref.d + limit)},
         {std::max(fd.t.minDeg, ref.w - limit), std::min(fd.t.maxDeg, ref.w + limit)}}};
    const auto cost = [&](const std::array<double, 3>& a) {
        const Quat rf = upperarm * rig::clampQuat(fb, rig::paramsToQuat(fb, {f0.x, f0.y, a[2]}));
        const Quat rh = rf * rig::clampQuat(hb, rig::paramsToQuat(hb, {a[0], a[1], h0.z}));
        const double df = a[0] - ref.f;
        const double dd = a[1] - ref.d;
        const double dw = a[2] - ref.w;
        return 1 - math::dot(math::normalized(math::rotate(rh, gd)), target) +
               4e-6 * (df * df + dd * dd + dw * dw) + std::max(0.0, tuning.batClear + 3 - headGap(rh)) / 10 +
               legIn(rh) / 4;
    };
    std::array<double, 3> a{ref.f, ref.d, ref.w};
    for (std::size_t c = 0; c < 3; ++c) {
        a[c] = std::max(box[c][0], std::min(box[c][1], a[c]));
    }
    double c0 = cost(a);
    // A coarse look over the reachable box first: the descent alone stays in a valley the legs have moved
    // into.
    for (int i = 0; i <= 4; ++i) {
        for (int m = 0; m <= 4; ++m) {
            for (int n = 0; n <= 2; ++n) {
                const std::array<double, 3> b{box[0][0] + (box[0][1] - box[0][0]) * i / 4,
                                              box[1][0] + (box[1][1] - box[1][0]) * n / 2,
                                              box[2][0] + (box[2][1] - box[2][0]) * m / 4};
                const double c2 = cost(b);
                if (c2 < c0 - 1e-7) {
                    a = b;
                    c0 = c2;
                }
            }
        }
    }
    // Then a coordinate descent from there (`detail::descend` without its first clamp: a point of the grid
    // may lie an ulp outside the box, and the prototype keeps it).
    for (const double step : {24.0, 12.0, 6.0, 3.0, 1.5}) {
        for (int rep = 0; rep < 4; ++rep) {
            bool moved = false;
            for (std::size_t c = 0; c < 3; ++c) {
                for (const double sign : {1.0, -1.0}) {
                    std::array<double, 3> b = a;
                    b[c] = std::max(box[c][0], std::min(box[c][1], b[c] + sign * step));
                    const double c2 = cost(b);
                    if (c2 < c0 - 1e-7) {
                        a = b;
                        c0 = c2;
                        moved = true;
                    }
                }
            }
            if (!moved) {
                break;
            }
        }
    }
    state.aim = WristAngles{a[0], a[1], a[2]};
    state.errorDeg = std::acos(std::max(-1.0, std::min(1.0, 1 - c0))) / detail::degToRad;

    // The answer smoothed over ~0.025 s: neighbouring solutions alternate where a limit (the ground, a leg)
    // is met.
    WristAngles smooth = *state.aim;
    if (state.smoothed && dt > 0) {
        const double e = 1 - std::exp(-dt / 0.025);
        smooth = {state.smoothed->f + (a[0] - state.smoothed->f) * e,
                  state.smoothed->d + (a[1] - state.smoothed->d) * e,
                  state.smoothed->w + (a[2] - state.smoothed->w) * e};
    }
    state.smoothed = smooth;
    pose.joints[HandR] = {smooth.f, smooth.d, h0.z};
    pose.joints[ForearmR] = {f0.x, f0.y, smooth.w};
    // The prototype replaces the pose's grips with the bat's alone.
    pose.attachmentDirection = {};
    pose.attachmentDirection[bat] = batGrip(body, tuning, k);
    pose.gripK = k;
}

} // namespace prkos::biped
