#include "prkos/motion/biped/style.hpp"

#include "common.hpp"
#include "prkos/math/spring.hpp"
#include "prkos/motion/biped/bat.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::biped {

using math::Vec3;

namespace {

/// The spring frequency of an upper-body bone (the prototype's `STYLE.freq[nameOf(id)]`); 0 for the rest.
double frequencyOf(const StyleTuning::Freq& f, Bone b) {
    switch (b) {
    case Spine1:
        return f.spine1;
    case Spine2:
        return f.spine2;
    case Spine3:
        return f.spine3;
    case Neck:
        return f.neck;
    case Head:
        return f.head;
    case ClavicleR:
    case ClavicleL:
        return f.clavicle;
    case UpperarmR:
    case UpperarmL:
        return f.upperarm;
    case ForearmR:
    case ForearmL:
        return f.forearm;
    case HandR:
    case HandL:
        return f.hand;
    default:
        return 0;
    }
}

/// One damped spring step at `hz` (the prototype's `spring` wrapper over `math.spring`).
math::Spring spring(double x, double v, double target, double hz, double zeta, double dt) {
    return math::springStep({x, v}, target, 2 * 3.14159265358979323846 * hz, zeta, dt);
}

} // namespace

Pose applyStyle(const Body& body, const Tuning& tuning, const StyleTuning& style, StyleState& state,
                const Pose& pose, double dtSeconds, const StyleOptions& options) {
    const double level = options.level ? *options.level : style.level;
    const double zeta = detail::lerpTable(std::span<const std::array<double, 2>>(style.zeta), level);
    const double ex = 1 + style.exaggerate * level;
    Pose out = pose;
    for (int b = 0; b < boneCount; ++b) {
        const double f = frequencyOf(style.freq, static_cast<Bone>(b));
        if (f == 0 || !body.bone(static_cast<Bone>(b)).dof) {
            continue;
        }
        const std::size_t i = static_cast<std::size_t>(b);
        const Vec3 t = pose.joints[i];
        const Vec3 b0 = options.base ? (*options.base)[i] : Vec3{};
        const Vec3 target{b0.x + (t.x - b0.x) * ex, b0.y + (t.y - b0.y) * ex, b0.z + (t.z - b0.z) * ex};
        if (!state.position[i] || !(dtSeconds > 0)) {
            state.position[i] = target;
            state.velocity[i] = {};
        } else {
            Vec3& x = *state.position[i];
            Vec3& v = state.velocity[i];
            for (int k = 0; k < 3; ++k) {
                const math::Spring r = spring(x[k], v[k], target[k], f, zeta, std::min(dtSeconds, 0.1));
                x[k] = r.x;
                v[k] = r.v;
            }
        }
        // A spring can carry a sprinting elbow past half a turn. After conversion
        // to a quaternion this would clamp to the opposite end of the joint's range.
        // Preserve the spring's momentum and constrain just the displayed angles.
        const Vec3 p = *state.position[i];
        const bool wraps = p.x * p.x + p.y * p.y >= 180 * 180 || std::abs(p.z) >= 180;
        out.joints[i] = wraps ? rig::clampParams(body.bone(static_cast<Bone>(b)), p) : p;
    }
    // Hair: bends back when the body accelerates forward (the root's horizontal acceleration, m/s^2).
    const StyleTuning::Hair& hair = style.hair;
    const double unitsPerCm = body.unitsPerCm();
    const double rx = pose.root.x;
    double bend = state.hair;
    double bendRate = state.hairV;
    if (dtSeconds > 0 && state.rootX) {
        const double vel = (rx - *state.rootX) / dtSeconds / unitsPerCm / 100;
        const double acc = state.rootSpeed ? (vel - *state.rootSpeed) / dtSeconds : 0;
        state.rootSpeed = vel;
        const double dir = std::cos(pose.yawDeg * 3.14159265358979323846 / 180) >= 0 ? 1 : -1;
        const double target = std::max(-hair.max, std::min(hair.max, hair.gain * acc * dir * (1 + level)));
        const math::Spring r = spring(bend, bendRate, target, hair.freq, hair.zeta, std::min(dtSeconds, 0.1));
        bend = r.x;
        bendRate = r.v;
    }
    state.rootX = rx;
    state.hair = bend;
    state.hairV = bendRate;
    out.hairBend = bend;
    // The springs lag the wrist behind the arm: the bat would swing through the head again - the carry's
    // clearance last.
    if (body.attachment("bat") >= 0) {
        batClear(body, tuning, out,
                 SolveOptions{.cheat = options.cheat ? *options.cheat : Cheat{10, 20, 25}});
    }
    return out;
}

} // namespace prkos::biped
