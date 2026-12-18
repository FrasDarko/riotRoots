// The head's look. Ported from the prototype's src/actor/swing.js (look).
#include "prkos/motion/biped/look.hpp"

#include "prkos/math/easing.hpp"
#include "swingInternal.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::biped {

using math::Quat;
using math::Vec3;
using namespace detail;

namespace {

using math::clamp;

/// A joint's room from its pose either way: the twist's interval and the flexion's, the flexion's side of
/// the swing ellipse at its bend.
struct Room {
    std::array<double, 2> twist;
    std::array<double, 2> flexion;
};

Room roomOf(const rig::Dof& d, Vec3 p) {
    const double B = p.y > 0 ? d.b.maxDeg : -d.b.minDeg;
    const double s = B > 0 ? std::sqrt(std::max(0.0, 1 - (p.y / B) * (p.y / B))) : 1;
    return {{std::min(0.0, d.t.minDeg - p.z), std::max(0.0, d.t.maxDeg - p.z)},
            {std::min(0.0, d.a.minDeg * s - p.x), std::max(0.0, d.a.maxDeg * s - p.x)}};
}

/// Two joints' shares of an angle: the neck 0.4 of it within its room, the head the rest within its.
std::array<double, 2> share(double v, const std::array<double, 2>& n, const std::array<double, 2>& h) {
    const double a = clamp(0.4 * v, n[0], n[1]);
    return {a, clamp(v - a, h[0], h[1])};
}

double wrapTurn(double x) {
    return x - 360 * jsRound(x / 360);
}

} // namespace

Pose lookAt(const Body& body, const LookTuning& LOOK, const Pose& pose, std::optional<Vec3> target, double k,
            const SolveOptions& fo, LookState& ls, double dt) {
    if (!(k > 1e-4)) {
        return pose;
    }
    const auto par = [&](Bone id) {
        return pose.hasRotation(id)
                   ? rig::quatToParams(body.bone(id), pose.rotations[static_cast<std::size_t>(id)])
                   : pose.joints[static_cast<std::size_t>(id)];
    };
    // The face's axis in the head's frame; up, forward and the side in the upper chest's (spine3), from the
    // stand.
    if (!ls.face) {
        Pose stand;
        stand.joints = namedPose("stand");
        stand.yawDeg = 0;
        const Solved r0 = solve(body, grounded(body, stand, 0, 0, {}), {});
        const Quat Ci = math::conjugate(r0.bones[Spine3].rotation);
        LookState::Face f;
        f.faceInHead =
            math::rotate(math::conjugate(r0.bones[Head].rotation), math::rotate(r0.worldRotation, {1, 0, 0}));
        f.up = math::normalized(math::rotate(Ci, {0, -1, 0}));
        const Vec3 fwd = math::rotate(Ci, math::rotate(r0.worldRotation, {1, 0, 0}));
        f.forward = math::normalized(fwd - f.up * math::dot(fwd, f.up));
        f.side = math::cross(f.up, f.forward);
        ls.face = f;
    }
    const LookState::Face L3 = *ls.face;
    const Vec3 nk = par(Neck);
    const Vec3 hd = par(Head);
    const Room rN = roomOf(*body.bone(Neck).dof, nk);
    const Room rH = roomOf(*body.bone(Head).dof, hd);
    const std::array<double, 2> yR{std::max(-LOOK.yaw, rN.twist[0] + rH.twist[0]),
                                   std::min(LOOK.yaw, rN.twist[1] + rH.twist[1])};
    const std::array<double, 2> pR{std::max(LOOK.pitch[0], rN.flexion[0] + rH.flexion[0]),
                                   std::min(LOOK.pitch[1], rN.flexion[1] + rH.flexion[1])};
    const auto mk = [&](double y, double p, double kk) {
        Pose o = pose;
        const std::array<double, 2> Y = share(y * kk, rN.twist, rH.twist);
        const std::array<double, 2> P = share(p * kk, rN.flexion, rH.flexion);
        o.joints[Neck] = {nk.x + P[0], nk.y, nk.z + Y[0]};
        o.joints[Head] = {hd.x + P[1], hd.y, hd.z + Y[1]};
        o.clearRotation(Neck);
        o.clearRotation(Head);
        return o;
    };
    if (!ls.started) {
        ls.started = true;
        ls.y = 0;
        ls.p = 0;
        ls.vy = 0;
        ls.vp = 0;
    }
    // Past the room the head shows the same: held to it (its speed out of it gone), a target coming back is
    // followed at once.
    const auto hold = [](double& x, double& v, const std::array<double, 2>& r) {
        const double c = clamp(x, r[0], r[1]);
        if (c != x) {
            x = c;
            if ((c - (r[0] + r[1]) / 2) * v > 0) {
                v = 0;
            }
        }
    };
    hold(ls.y, ls.vy, yR);
    hold(ls.p, ls.vp, pR);
    if (target && dt > 0) {
        const auto ae = [&](const Solved& r, Vec3 v) {
            const Vec3 l = math::rotate(math::conjugate(r.bones[Spine3].rotation), v);
            return std::array<double, 2>{std::atan2(math::dot(l, L3.side), math::dot(l, L3.forward)) /
                                             swingDegToRad,
                                         std::asin(clamp(math::dot(l, L3.up), -1, 1)) / swingDegToRad};
        };
        struct Face {
            Vec3 f, c;
            Quat Rw;
            Solved r;
            std::array<double, 2> ae;
        };
        const auto face = [&](double y, double p) {
            Solved r = solve(body, mk(y, p, 1), fo);
            const Vec3 f = math::rotate(r.bones[Head].rotation, L3.faceInHead);
            return Face{f, r.points[HeadCentre], r.worldRotation, r, ae(r, f)};
        };
        // The face kept turned toward the viewer as fk's cheat turns it (the direction to the target turned
        // by as much about the body's vertical): a target straight ahead leaves the head as it was.
        const double ch = fo.cheat ? fo.cheat->head : 0;
        const Quat cq = math::rotY(-ch * std::cos(pose.yawDeg * swingDegToRad) * swingDegToRad);
        const auto want = [&](const Face& f0) {
            return math::rotate(f0.Rw, math::rotate(cq, math::rotate(math::conjugate(f0.Rw),
                                                                     math::normalized(*target - f0.c))));
        };
        double y = ls.y;
        double p = ls.p;
        for (int it = 0; it < 2; ++it) {
            // finite differences into the room (at its edge the step out would read 0)
            const double hy = y + 1 <= yR[1] ? 1 : -1;
            const double hp = p + 1 <= pR[1] ? 1 : -1;
            const Face f0 = face(y, p);
            const Face fy = face(y + hy, p);
            const Face fp = face(y, p + hp);
            const std::array<double, 2> w = ae(f0.r, want(f0));
            const std::array<double, 2> Jy{wrapTurn(fy.ae[0] - f0.ae[0]) * hy, (fy.ae[1] - f0.ae[1]) * hy};
            const std::array<double, 2> Jp{wrapTurn(fp.ae[0] - f0.ae[0]) * hp, (fp.ae[1] - f0.ae[1]) * hp};
            double ez = wrapTurn(w[0] - f0.ae[0]);
            const double el = w[1] - f0.ae[1];
            // (behind her, round the side the head is already turned to - not across from one side to the
            // other -, from ahead round toward the viewer)
            if (std::abs(ez) > 150) {
                double sd = jsSign(Jy[0] * y);
                if (sd == 0 || std::isnan(sd)) {
                    sd = jsSign(wrapTurn(ae(f0.r, {0, 0, -1})[0] - f0.ae[0]));
                    if (sd == 0 || std::isnan(sd)) {
                        sd = 1;
                    }
                }
                if (jsSign(ez) != sd) {
                    ez -= 360 * jsSign(ez);
                }
            }
            // the yaw from the azimuth, the pitch from the elevation (Jacobi steps: coupled, an azimuth out
            // of reach - behind her - would drive the pitch to its end)
            const double lm = 1e-3;
            y = clamp(y + clamp(Jy[0] * ez / (Jy[0] * Jy[0] + lm), -30, 30), yR[0], yR[1]);
            p = clamp(p + clamp(Jp[1] * el / (Jp[1] * Jp[1] + lm), -30, 30), pR[0], pR[1]);
        }
        // followed by a critically damped spring (no start or stop at once), its speed at most LOOK.rate
        const double w = LOOK.w;
        const int n = std::max(1, static_cast<int>(std::ceil(dt / 0.004)));
        const double hh = dt / n;
        for (int i = 0; i < n; ++i) {
            ls.vy = clamp(ls.vy + (w * w * (y - ls.y) - 2 * w * ls.vy) * hh, -LOOK.rate, LOOK.rate);
            ls.y += ls.vy * hh;
            ls.vp = clamp(ls.vp + (w * w * (p - ls.p) - 2 * w * ls.vp) * hh, -LOOK.rate, LOOK.rate);
            ls.p += ls.vp * hh;
        }
    }
    return mk(ls.y, ls.p, k);
}

} // namespace prkos::biped
