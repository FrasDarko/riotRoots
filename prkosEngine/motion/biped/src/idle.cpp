#include "prkos/motion/biped/idle.hpp"

#include "common.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/math/quaternion.hpp"
#include "prkos/motion/biped/crouch.hpp"
#include "prkos/motion/rig/ik.hpp"

#include <cmath>
#include <numbers>

namespace prkos::biped {

using math::Quat;
using math::Vec3;

namespace {

constexpr double pi = std::numbers::pi;

/// Breathing, 0..1, from the breath's phase: rising over the inspiratory share, then falling.
double breathAt(double phase, double inspiratoryShare) {
    return phase < inspiratoryShare
               ? math::smoothstep(phase / inspiratoryShare)
               : 1 - math::smoothstep((phase - inspiratoryShare) / (1 - inspiratoryShare));
}

/// Where the legs stand and how their feet turn: fixed for the frame.
struct Feet {
    std::array<Vec3, 2> anchor{};    ///< World ankles.
    std::array<Quat, 2> footWorld{}; ///< The template's foot rotations.
    std::array<double, 2> down{
        1, 1}; ///< A settling foot: how far it has come down (turns about its ball by it).
    std::array<Vec3, 2> footForward{}; ///< The foot's forward direction, horizontal.
    std::array<Vec3, 2> pole{};
    std::array<Vec3, 2> ball{}; ///< The ball in the foot's frame (cm).
};

/// The legs of a pose: the pelvis lowered until both legs reach their ankles, the legs to the anchored
/// ankles by IK, the feet keeping the template's world rotation unless the ankle would dorsiflex past
/// `crouch.heel`: then the heel rises, the foot turning about its ball (the angle kept from the last frame
/// and corrected once a call). Returns the heels' rise.
std::array<double, 2> placeLegs(const Body& body, const Tuning& tuning, const Feet& feet,
                                const SolveOptions& fo, const std::array<double, 2>& heel0, Pose& ps) {
    const double unitsPerCm = body.unitsPerCm();
    const Vec3 up{0, -1, 0};
    const Tuning::Crouch::Heel& hl = tuning.crouch.heel;
    const auto soft = [&](double x) {
        return x <= -hl.soft ? 0 : x >= hl.soft ? x : (x + hl.soft) * (x + hl.soft) / (4 * hl.soft);
    };

    // Down until both legs reach (the loaded leg straightens, as in relaxed standing).
    Solved r1 = solve(body, ps, fo);
    const double rootY0 = ps.root.y;
    for (int it = 0; it < 3; ++it) {
        double excess = 0;
        double lowest = 0;
        for (const Side s : sides) {
            const rig::Bone& sh = body.bone(sided(ShankR, s));
            const double reach = (math::length(sh.at) + math::length(sh.to)) * unitsPerCm * 0.9985;
            excess = std::max(excess,
                              math::length(feet.anchor[index(s)] - r1.bones[sided(ThighR, s)].start) - reach);
            lowest = rootY0 + detail::mostLowered * reach;
        }
        if (excess <= 0 || ps.root.y >= lowest) {
            break;
        }
        ps.root = {ps.root.x, std::min(lowest, ps.root.y + excess * 1.05), ps.root.z};
        r1 = solve(body, ps, fo);
    }

    // The legs by IK for given heel rises; the foot turned about its ball moves the ankle.
    const auto legsFor = [&](const std::array<double, 2>& rise) {
        std::array<rig::LimbRotations, 2> out{};
        for (const Side s : sides) {
            const std::size_t i = index(s);
            const Quat fR =
                rise[i] > 0 ? feet.footWorld[i] * math::rotZ(-rise[i] * detail::degToRad) : feet.footWorld[i];
            const Vec3 anchor = rise[i] > 0 ? math::madd(feet.anchor[i],
                                                         math::rotate(feet.footWorld[i], feet.ball[i]) -
                                                             math::rotate(fR, feet.ball[i]),
                                                         unitsPerCm * feet.down[i])
                                            : feet.anchor[i];
            const rig::LimbRotations ik = rig::twoBone(body.skeleton(), r1, sided(ThighR, s),
                                                       sided(ShankR, s), anchor, feet.pole[i], 1);
            out[i] = ik;
            ps.setRotation(sided(ThighR, s), ik.upper);
            ps.setRotation(sided(ShankR, s), ik.lower);
            const Quat thigh = r1.bones[Pelvis].rotation * ik.upper;
            const Quat shank = thigh * ik.lower;
            ps.setRotation(sided(FootR, s), math::conjugate(shank) * fR);
        }
        return out;
    };
    const std::array<rig::LimbRotations, 2> ik0 = legsFor(heel0);
    std::array<double, 2> rise{};
    for (const Side s : sides) {
        const std::size_t i = index(s);
        const Vec3 kv = ik0[i].middle - ik0[i].end;
        rise[i] = soft(std::atan2(math::dot(kv, feet.footForward[i]), math::dot(kv, up)) / detail::degToRad -
                       hl.df);
    }
    if (rise[0] != heel0[0] || rise[1] != heel0[1]) {
        legsFor(rise);
    }
    // The toes stay flat on the ground as the heel rises.
    for (const Side s : sides) {
        if (rise[index(s)] > 0) {
            ps.joints[sided(ToesR, s)].x += rise[index(s)];
        }
    }
    return rise;
}

} // namespace

double idleWeight(const Tuning::Idle::Shift& shift, double tSeconds, double seed) {
    const double c = shift.interval;
    const double t = tSeconds;
    const auto level = [&](double i) {
        return shift
            .levels[static_cast<std::size_t>(std::floor(detail::hash01(i, seed) * shift.levels.size()))];
    };
    const auto start = [&](double i) {
        return i * c + c * (0.5 - shift.spread / 2 + shift.spread * detail::hash01(i, seed + 7));
    };
    double k = std::floor(t / c);
    if (t < start(k)) {
        k--;
    }
    return level(k - 1) + (level(k) - level(k - 1)) * math::smoothstep((t - start(k)) / shift.duration);
}

Pose idle(const Body& body, const Tuning& tuning, IdleState& st, const IdleInput& in) {
    const Tuning::Idle& p = tuning.idle;
    const double unitsPerCm = body.unitsPerCm();
    const double t = in.timeSeconds;
    const double amp = in.amp;
    const double exertion = std::max(0.0, std::min(1.0, in.exertion));
    const double seed = in.seed != 0 && !std::isnan(in.seed) ? in.seed : 1;
    const std::array<rig::JointParams, rig::maxBones> base = in.base ? *in.base : namedPose("stand");
    const SolveOptions fo{.cheat = in.cheat, .rhythm = in.rhythm};

    // The template: the standing pose with its soles on the ground at (x, y).
    Pose standing;
    standing.joints = base;
    standing.yawDeg = in.yawDeg;
    const Pose tpl = grounded(body, standing, in.x, in.y, fo);
    const Solved rt = solve(body, tpl, fo);

    // The feet: where the template puts them, or where they are; a settling foot on its way to its anchor.
    Feet feet;
    for (const Side s : sides) {
        const std::size_t i = index(s);
        feet.anchor[i] = rt.bones[sided(ShankR, s)].end;
        feet.footWorld[i] = rt.bones[sided(FootR, s)].rotation;
        if (in.anchors[i]) {
            feet.anchor[i] = *in.anchors[i];
        }
    }
    for (const Side s : sides) {
        const std::size_t i = index(s);
        const std::optional<IdleSettle>& settle = in.settle[i];
        if (settle && settle->tSeconds < settle->durationSeconds) {
            const double u = math::smoothstep(settle->tSeconds / settle->durationSeconds);
            const Vec3 a2 = math::lerp(settle->from, feet.anchor[i], u);
            feet.anchor[i] = {a2.x, a2.y - std::sin(pi * u) * 6 * unitsPerCm, a2.z};
            feet.down[i] = u;
        }
    }
    const Vec3 fwd = math::rotate(rt.worldRotation, {1, 0, 0});
    const Vec3 right = math::rotate(rt.worldRotation, {0, 0, 1});
    const double hipH = (feet.anchor[0].y - rt.bones[Pelvis].start.y) / unitsPerCm;

    // Breathing: the phase advances with the rate, kept in the state so the rate can change smoothly.
    const Tuning::Idle::Breath& br = p.breath;
    const double rate = br.rateRest + (br.rateMax - br.rateRest) * exertion;
    const double depth = 1 + (br.depthMax - 1) * exertion;
    const double dt = st.lastTime ? std::max(0.0, std::min(0.25, t - *st.lastTime)) : 0;
    st.phase = std::fmod(st.phase + dt * rate / 60, 1);
    st.lastTime = t;
    const double b = breathAt(st.phase, br.inspShare) * depth * amp;

    // Sway and weight.
    const Tuning::Idle::Sway& sw = p.sway;
    const double th = amp * sw.rms * std::numbers::sqrt2 * 0.5 *
                      (std::sin(2 * pi * sw.f1 * t + 1.3 * seed) + std::sin(2 * pi * sw.f2 * t + 0.7 * seed));
    const double w = amp * idleWeight(p.shift, t, seed);
    std::array<rig::JointParams, rig::maxBones> j = base;
    j[Pelvis].x += th;
    j[Pelvis].y += -w * p.shift.obliquity;
    // The spine bends back over the loaded leg so the head stays above the feet (righting).
    j[Spine1].y += 0.6 * w * p.shift.obliquity;
    j[Spine2].y += 0.3 * w * p.shift.obliquity;
    j[Neck].y += 0.1 * w * p.shift.obliquity;
    // Breathing: the chest extends, the clavicles rise, the neck keeps the head level.
    j[Spine3].x += -b * br.spineExt;
    j[Neck].x += b * br.spineExt;
    j[ClavicleR].x += b * br.clavicle;
    j[ClavicleL].x += b * br.clavicle;
    // The pelvis over the loaded leg, and forward with the lean (a rotation about the ankles).
    Vec3 root = math::madd(tpl.root, right, w * p.shift.pelvis * unitsPerCm);
    root = math::madd(root, fwd, hipH * std::sin(th * pi / 180) * unitsPerCm);
    // A stop's absorption: the pelvis lower and behind the feet, the trunk leaning back.
    if (in.brake) {
        root = math::madd(Vec3{root.x, root.y + in.brake->dropCm * unitsPerCm, root.z}, fwd,
                          -in.brake->backCm * unitsPerCm);
        detail::leanTrunk(j, in.brake->leanDeg);
    }

    // The legs reach the anchored ankles, the knees toward the front - crouched, toward the way the foot
    // points (the knee over the toes).
    const double ck = std::max(0.0, std::min(1.0, in.crouch));
    const Vec3 up{0, -1, 0};
    for (const Side s : sides) {
        const std::size_t i = index(s);
        const Vec3 f = math::rotate(feet.footWorld[i], {1, 0, 0});
        const Vec3 fh = math::normalized(f - up * math::dot(f, up));
        feet.footForward[i] = fh;
        feet.pole[i] = ck > 0 ? math::normalized(math::lerp(fwd, fh, ck)) : fwd;
        feet.ball[i] = body.bone(sided(ToesR, s)).at + body.skeleton().points()[sided(BallR, s)].offset;
    }
    const auto legs = [&](const std::array<rig::JointParams, rig::maxBones>& joints, Vec3 at) {
        Pose ps;
        ps.joints = joints;
        ps.root = at;
        ps.yawDeg = in.yawDeg;
        ps.breath = b;
        const std::array<double, 2> rise = placeLegs(body, tuning, feet, fo, st.heelDeg, ps);
        return std::pair{ps, rise};
    };
    if (!(ck > 0)) {
        st.crouchShift = 0;
        auto [pose, rise] = legs(j, root);
        st.heelDeg = rise;
        return pose;
    }

    // Crouched: the trunk leaned, the arms hanging from it with the elbows bent, the pelvis lower by
    // smoothstep(k); then moved along the way she faces until her centre of mass is where it is upright
    // this frame, over the same feet (the difference is the crouch's alone - none as k goes to 0).
    const Tuning::Crouch c = crouchShape(tuning);
    const Pose upright = legs(j, root).first;
    const double fwdC = math::dot(solve(body, upright, fo).centreOfMass, fwd);
    detail::leanTrunk(j, c.lean * ck);
    for (const Side s : sides) {
        j[sided(UpperarmR, s)].x += c.arm * c.lean * ck;
        j[sided(ForearmR, s)].x += c.elbow * ck;
    }
    const Vec3 rootC{root.x, root.y + c.drop * math::smoothstep(ck) * unitsPerCm, root.z};
    double shift = st.crouchShift;
    std::pair<Pose, std::array<double, 2>> placed{};
    for (int it = 0; it < c.balance; ++it) {
        placed = legs(j, math::madd(rootC, fwd, shift));
        const double err = math::dot(solve(body, placed.first, fo).centreOfMass, fwd) - fwdC;
        if (std::abs(err) < 0.02 * unitsPerCm) {
            break;
        }
        shift -= err / 0.8;
        if (it == c.balance - 1) {
            placed = legs(j, math::madd(rootC, fwd, shift));
        }
    }
    st.crouchShift = shift;
    st.heelDeg = placed.second;
    return placed.first;
}

} // namespace prkos::biped
