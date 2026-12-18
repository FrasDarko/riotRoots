#include "gaitSetup.hpp"

#include "common.hpp"
#include "follow.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/motion/biped/crouch.hpp"
#include "prkos/motion/biped/gait.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <type_traits>

namespace prkos::biped {

namespace {

using detail::degToRad;
using math::smoothstep;

/// Walking key angles at v from the Moissenet regressions (`Tuning::gait.walk.moissenet`): [thigh, shank]
/// from the vertical at contact, mid-stance (+ its share of the stance) and toe-off, the swing's knee peak
/// [thigh, knee, share], the late swing's key and the stance share. Prototype: `walkAngles(v)`.
struct WalkAngles {
    std::array<double, 3> late{};
    std::array<double, 2> ic{};
    std::array<double, 3> ms{};
    std::array<double, 2> to{};
    std::array<double, 3> sp{};
    double duty = 0;
};

WalkAngles walkAngles(const Tuning& tuning, double v) {
    const Tuning::Gait::Walk::Moissenet& m = tuning.gait.walk.moissenet;
    const double d = v - m.v0;
    const auto at = [&](const std::array<double, 2>& c) { return c[0] + c[1] * d; };
    const double fo = at(m.foTiming);
    const double ic = at(m.fs) - m.tilt;
    const double to = at(m.fo) - m.tilt;
    const double ms = m.msHip - m.tilt;
    const double sw = at(m.swingThigh);
    // Late swing: the hip's swing maximum 28.6 deg (+4.6 per m/s) at 87.6 % (Moissenet [M]), the knee ~12
    // there (between Novacheck's 20 at 87 % and Moissenet's 7.9 at 90.7 % [D]).
    const double late = at({28.6, 4.6}) - m.tilt;
    const double uLate = std::max(0.5, std::min(0.97, (0.876 - fo) / (1 - fo)));
    return {.late = {uLate, late, late - 12},
            .ic = {ic, ic - m.kneeFS},
            .ms = {ms, ms - m.msKnee, m.msAt},
            .to = {to, to - at(m.kneeFO)},
            .sp = {sw, at(m.swingKnee), std::max(0.05, std::min(0.95, (at(m.swingAt) - fo) / (1 - fo)))},
            .duty = fo};
}

std::array<double, 2> rot2(double x, double y, double a) {
    return {x * std::cos(a) - y * std::sin(a), x * std::sin(a) + y * std::cos(a)};
}

double value(double x, double /*v*/) {
    return x;
}
template <std::size_t N> double value(const std::array<std::array<double, 2>, N>& table, double v) {
    return detail::lerpTable(table, v);
}

/// The setup of one mode, the walk's or the run's table (`W`).
template <typename W>
detail::ModeSetup setupFor(const Body& body, const Tuning& tuning, const W& w, double v, bool run,
                           double ck) {
    const Tuning::Gait& g = tuning.gait;
    const double unitsPerCm = body.unitsPerCm();
    const double d2r = degToRad;
    const std::optional<Tuning::Crouch> c =
        !run && ck > 0 ? std::optional(crouchShape(tuning)) : std::nullopt;
    StrideParams gp = gaitParams(tuning, v, run);
    if (c) {
        // Crouched: the stride shorter at the same speed.
        const double cs = 1 + (c->stride - 1) * ck;
        gp = {gp.strideHz / cs, gp.strideM * cs, gp.duty, gp.cadenceSpm / cs};
    }
    const auto val = [&](const auto& x) { return value(x, v); };
    const double T = math::length(body.bone(ShankR).at);
    const double Lsh = math::length(body.bone(ShankR).to);
    const double Lu = gp.strideM * 100 * unitsPerCm;
    // Crouched, every key's foot where the upright key puts it under the hip, the hip `drop` lower and the
    // foot `ahead` further forward: the thigh and the shank from the two links, the knee forward [D].
    const auto low = [&](std::array<double, 2> a2) -> std::array<double, 2> {
        if (!c) {
            return a2;
        }
        const double x = T * std::sin(a2[0] * d2r) + Lsh * std::sin(a2[1] * d2r) + c->ahead * smoothstep(ck);
        const double y = T * std::cos(a2[0] * d2r) + Lsh * std::cos(a2[1] * d2r) - c->drop * smoothstep(ck);
        const double dd = std::max(std::abs(T - Lsh) + 1e-3, std::min(T + Lsh - 1e-3, std::hypot(x, y)));
        const double b0 = std::atan2(x, y) / d2r;
        const double aT = std::acos((T * T + dd * dd - Lsh * Lsh) / (2 * T * dd)) / d2r;
        const double aL = std::acos((Lsh * Lsh + dd * dd - T * T) / (2 * Lsh * dd)) / d2r;
        return {b0 + aT, b0 - aL};
    };
    std::array<double, 2> ic{};
    std::array<double, 2> toA{};
    std::array<double, 3> ms1{};
    std::array<double, 3> sp{};
    std::optional<WalkAngles> wa;
    if (run) {
        ic = detail::lerpTable(w.ic, v);
        toA = detail::lerpTable(w.to, v);
        ms1 = detail::lerpTable(w.ms, v);
        sp = detail::lerpTable(w.swingPeak, v);
    } else {
        wa = walkAngles(tuning, v);
        ic = wa->ic;
        toA = wa->to;
        ms1 = wa->ms;
        sp = wa->sp;
    }
    const double alpha = val(w.strikePitch);
    const double toeOff = val(w.toeOffPitch);
    const double toeMax = w.toeMax;
    // A forefoot strike turns about the first MTP joint, 2 cm above the sole: ankle = MTP + rot (-12.4, 4.7).
    std::array<double, 2> strikeRel = rot2(6, 6.7, alpha * d2r);
    if (!(alpha >= 0)) {
        const std::array<double, 2> r2 = rot2(-12.4, 4.7, alpha * d2r);
        strikeRel = {r2[0], 2 + r2[1]};
    }
    // The ankle's advance as the foot rolls from its strike pose to its toe-off pose (cm, from the heel's
    // flat ground position).
    const double ankleAtTO = toeOff <= toeMax ? 18.4 + rot2(-12.4, 4.7, -toeOff * d2r)[0]
                                              : 26.3 + rot2(-7.9, 2, -(toeOff - toeMax) * d2r)[0] +
                                                    rot2(-12.4, 4.7, -toeOff * d2r)[0];
    const double ankleAtIC = alpha >= 0 ? strikeRel[0] : 18.4 + strikeRel[0];
    const double roll = (ankleAtTO - ankleAtIC) * unitsPerCm;
    // Stance: the measured stance share x the stride fixes the body's travel in stance; the contact,
    // mid-stance and toe-off thigh angles are scaled by one factor (the knee flexion kept) so the leg's
    // excursion plus the foot's roll covers it [D] (by bisection).
    const double dMeas = gp.duty * Lu;
    const auto scaleA = [](std::array<double, 2> a2, double k) -> std::array<double, 2> {
        return {a2[0] * k, a2[0] * k - (a2[0] - a2[1])};
    };
    const auto reachOf = [&](double k) {
        const std::array<double, 2> i2 = scaleA(ic, k);
        const std::array<double, 2> t2 = scaleA(toA, k);
        return (T * (std::sin(i2[0] * d2r) - std::sin(t2[0] * d2r)) +
                Lsh * (std::sin(i2[1] * d2r) - std::sin(t2[1] * d2r))) *
                   unitsPerCm +
               roll;
    };
    double klo = 0.4;
    double khi = 2.0;
    for (int it = 0; it < 30; ++it) {
        const double km = (klo + khi) / 2;
        if (reachOf(km) < dMeas) {
            klo = km;
        } else {
            khi = km;
        }
    }
    const double kAng = (klo + khi) / 2;
    const std::array<double, 2> icS = scaleA(ic, kAng);
    const std::array<double, 2> icRaw = ic;
    ic = low(icS);
    toA = low(scaleA(toA, kAng));
    const std::array<double, 2> msL = low({ms1[0] * kAng, ms1[0] * kAng - (ms1[0] - ms1[1])});
    const std::array<double, 2> spL = low({sp[0], sp[0] - sp[1]});
    const std::array<double, 3> spC = c ? std::array<double, 3>{spL[0], spL[0] - spL[1], sp[2]} : sp;
    const double ahead = (T * std::sin(ic[0] * d2r) + Lsh * std::sin(ic[1] * d2r)) * unitsPerCm;
    const double behind = -(T * std::sin(toA[0] * d2r) + Lsh * std::sin(toA[1] * d2r)) * unitsPerCm;
    const double duty = std::max(0.15, std::min(0.75, (ahead + behind + roll) / Lu));
    // The swing's keys after the peak knee flexion (walk: the hip's swing maximum; run: knee drive and
    // terminal swing), moved with the contact pose the stance scaled, more toward the contact [D].
    const std::array<double, 2> dI{icS[0] - icRaw[0], icS[1] - icRaw[1]};
    const Tuning::Gait::Drive& dr = g.drive;
    const double dk = run ? smoothstep((v - dr.v[0]) / (dr.v[1] - dr.v[0])) : 0;
    detail::ModeSetup s;
    const auto addKey = [&](const std::array<double, 3>& key) {
        if (!(key[0] > sp[2] + 0.02 && key[0] < 0.99)) {
            return;
        }
        const std::size_t i = s.keyCount;
        const double wk = std::pow((key[0] - sp[2]) / (1 - sp[2]), 2);
        const double kn = dr.knee * dk * (i == 0 ? 1 : i == 1 ? 0.5 : 0);
        const std::array<double, 2> l = low({key[1] + dI[0] * wk + kn, key[2] + dI[1] * wk});
        s.keys[s.keyCount++] = {key[0], l[0], l[1]};
    };
    if (wa) {
        addKey(wa->late);
    } else {
        for (const std::array<double, 3>& key : detail::lerpTable(g.run.swingKeys, v)) {
            addKey(key);
        }
    }
    const double cc = c ? ck : 0;
    const Tuning::Crouch& cr = c ? *c : tuning.crouch;
    s.run = run;
    s.fs = gp.strideHz;
    s.L = gp.strideM;
    s.Lu = Lu;
    s.duty = duty;
    s.dutyMeas = gp.duty;
    s.sf = gp.cadenceSpm;
    s.kAng = kAng;
    s.ic = ic;
    s.toA = toA;
    s.msA = {msL[0], msL[1], ms1[2]};
    s.sp = spC;
    s.alpha = alpha;
    s.toeOff = toeOff;
    s.toeMax = toeMax;
    s.strikeRel = strikeRel;
    s.ahead = ahead;
    s.heelRocker = w.heelRocker;
    s.heelOff = w.heelOff;
    s.swingPlantar = w.swingPlantar;
    s.dfMax = w.dfMax + (c ? cr.dfMax * ck : 0);
    s.stepWidth = w.stepWidth + cr.width * cc;
    s.toeOut = w.toeOut;
    s.yawA = val(w.pelvisYaw) + dr.pelvis * dk;
    s.obl = w.obliquity;
    s.tilt = val(w.tilt);
    s.tiltWave = run ? 2.75 : 1;
    s.armA = val(w.armAmp) * (1 + dr.arm * dk);
    s.el = w.elbow + cr.elbow * cc;
    s.drive = dk;
    s.yawPhase = w.yawPhase;
    s.oblPhase = w.oblPhase;
    s.elAmp = val(w.elbowAmp) * (1 + dr.elbow * dk);
    s.armMean = w.armMean + dr.armMean * dk + cr.arm * cr.lean * cc;
    if constexpr (std::is_same_v<W, Tuning::Gait::Run>) {
        s.lean = val(w.lean) + dr.lean * dk + cr.lean * cc;
        s.trunkWave = w.trunkWave + dr.trunkWave * dk;
        // The thorax's rotation in space: running its own wave; the head's share of it.
        s.thA = detail::thoraxYaw(body, tuning) + dr.thorax * dk;
        s.thPhase = w.thoraxPhase;
        s.headShare = w.headShare;
    } else {
        s.lean = 0 + cr.lean * cc;
        s.trunkWave = 0 + dr.trunkWave * dk;
        // Walking: against the pelvis (thoraxSpace x its rotation, opposite).
        s.thA = w.thoraxSpace * val(w.pelvisYaw);
        s.thPhase = w.yawPhase + 0.5;
        s.headShare = 0;
    }
    return s;
}

} // namespace

StrideParams gaitParams(const Tuning& tuning, double speedMs, bool run) {
    const Tuning::Gait& g = tuning.gait;
    const double v = speedMs;
    if (!run) {
        // Cadence: Bruderlin & Calvert; stance share: Moissenet's foot-off timing (female) [M].
        const double sf = std::sqrt(60 * std::max(v, 0.05) / (g.walk.k * g.h));
        const double fs = sf / 120;
        return {fs, v / fs, std::max(0.52, std::min(0.8, walkAngles(tuning, v).duty)), sf};
    }
    const double fs = detail::lerpTable(g.run.freq, v);
    return {fs, v / fs, detail::lerpTable(g.run.duty, v), fs * 120};
}

GaitCycle gaitCycle(const Body& body, const Tuning& tuning, double speedMs) {
    const double k = detail::roundHalfUp(std::max(0.05, speedMs) * 50) / 50;
    const detail::ModeSetup s = detail::modeSetup(body, tuning, k, false, 0);
    return {s.fs, s.L * 100, s.duty, s.armA, s.armMean, s.el, s.elAmp};
}

namespace detail {

ModeSetup modeSetup(const Body& body, const Tuning& tuning, double v, bool run, double ck) {
    return run ? setupFor(body, tuning, tuning.gait.run, v, true, ck)
               : setupFor(body, tuning, tuning.gait.walk, v, false, ck);
}

ModeSetup mixSetup(const ModeSetup& a, const ModeSetup& b, double k) {
    if (k <= 0) {
        return a;
    }
    if (k >= 1) {
        return b;
    }
    const auto mix = [k](double x, double y) { return x + (y - x) * k; };
    const auto mixArray = [&](const auto& x, const auto& y) {
        auto o = x;
        for (std::size_t i = 0; i < o.size(); ++i) {
            o[i] = mix(x[i], y[i]);
        }
        return o;
    };
    const ModeSetup& nearer = k < 0.5 ? a : b;
    ModeSetup o;
    o.run = nearer.run;
    o.keys = nearer.keys;
    o.keyCount = nearer.keyCount;
    o.fs = mix(a.fs, b.fs);
    o.L = mix(a.L, b.L);
    o.Lu = mix(a.Lu, b.Lu);
    o.duty = mix(a.duty, b.duty);
    o.dutyMeas = mix(a.dutyMeas, b.dutyMeas);
    o.sf = mix(a.sf, b.sf);
    o.kAng = mix(a.kAng, b.kAng);
    o.ic = mixArray(a.ic, b.ic);
    o.toA = mixArray(a.toA, b.toA);
    o.msA = mixArray(a.msA, b.msA);
    o.sp = mixArray(a.sp, b.sp);
    o.alpha = mix(a.alpha, b.alpha);
    o.toeOff = mix(a.toeOff, b.toeOff);
    o.toeMax = mix(a.toeMax, b.toeMax);
    o.strikeRel = mixArray(a.strikeRel, b.strikeRel);
    o.ahead = mix(a.ahead, b.ahead);
    o.heelRocker = mix(a.heelRocker, b.heelRocker);
    o.heelOff = mix(a.heelOff, b.heelOff);
    o.swingPlantar = mix(a.swingPlantar, b.swingPlantar);
    o.dfMax = mix(a.dfMax, b.dfMax);
    o.stepWidth = mix(a.stepWidth, b.stepWidth);
    o.toeOut = mix(a.toeOut, b.toeOut);
    o.yawA = mix(a.yawA, b.yawA);
    o.obl = mix(a.obl, b.obl);
    o.tilt = mix(a.tilt, b.tilt);
    o.tiltWave = mix(a.tiltWave, b.tiltWave);
    o.armA = mix(a.armA, b.armA);
    o.el = mix(a.el, b.el);
    o.lean = mix(a.lean, b.lean);
    o.trunkWave = mix(a.trunkWave, b.trunkWave);
    o.drive = mix(a.drive, b.drive);
    o.yawPhase = mix(a.yawPhase, b.yawPhase);
    o.oblPhase = mix(a.oblPhase, b.oblPhase);
    o.armMean = mix(a.armMean, b.armMean);
    o.elAmp = mix(a.elAmp, b.elAmp);
    o.thA = mix(a.thA, b.thA);
    o.thPhase = mix(a.thPhase, b.thPhase);
    o.headShare = mix(a.headShare, b.headShare);
    return o;
}

std::array<double, 2> hermiteKeys(std::span<const HermiteKey> keys, double u) {
    const std::size_t n = keys.size();
    if (u <= keys[0][0]) {
        return {keys[0][1], keys[0][2]};
    }
    if (u >= keys[n - 1][0]) {
        return {keys[n - 1][1], keys[n - 1][2]};
    }
    std::size_t i = 0;
    while (i < n - 2 && u > keys[i + 1][0]) {
        ++i;
    }
    const double t0 = keys[i][0];
    const double t1 = keys[i + 1][0];
    const double h = t1 - t0;
    const double t = (u - t0) / h;
    const auto tangent = [&](std::size_t j, std::size_t c) {
        const HermiteKey& a = keys[j > 0 ? j - 1 : 0];
        const HermiteKey& b = keys[std::min(n - 1, j + 1)];
        return (b[c] - a[c]) / std::max(1e-6, b[0] - a[0]);
    };
    const double h00 = 2 * t * t * t - 3 * t * t + 1;
    const double h10 = t * t * t - 2 * t * t + t;
    const double h01 = -2 * t * t * t + 3 * t * t;
    const double h11 = t * t * t - t * t;
    std::array<double, 2> out{};
    for (std::size_t c = 1; c <= 2; ++c) {
        out[c - 1] =
            h00 * keys[i][c] + h10 * h * tangent(i, c) + h01 * keys[i + 1][c] + h11 * h * tangent(i + 1, c);
    }
    return out;
}

} // namespace detail

} // namespace prkos::biped
