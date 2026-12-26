// The swing's state machine, its time laws and its plans. Ported from the prototype's src/actor/swing.js
// (update, strikeAt, strikePlan, releasePlan, planBat, planStrike, keysFor, planeOf).
#include "prkos/motion/biped/swing.hpp"

#include "prkos/math/easing.hpp"
#include "swingInternal.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace prkos::biped {

using math::Vec3;
using namespace detail;

namespace {

using math::clamp;
using math::minimumJerk;
using math::smoothstep;

/// A cubic from 0 to 1 with the slopes s0, s1 at its ends.
double herm(double u, double s0, double s1) {
    const double u2 = u * u;
    const double u3 = u2 * u;
    return (u3 - 2 * u2 + u) * s0 + (3 * u2 - 2 * u3) + (u3 - u2) * s1;
}

/// An angle moved by whole turns to the one nearest `to`.
double nearTurn(double v, double to) {
    return v + 360 * jsRound((to - v) / 360);
}

/// The load now: the keys at the aim, charge and left hand's share the state has.
SwingQuantities loadNow(const SwingTuning& swing, const SwingState& st) {
    return swingKeysFor(swing, st.aim, st.c, st.tw).L;
}

/// The wind-up's quantities: from where it started toward the load, over the coil.
SwingQuantities windQuantities(const SwingTuning& swing, SwingState& st) {
    const SwingKeysAt keys = swingKeysFor(swing, st.aim, st.c, st.tw);
    st.contactB = keys.C.b;
    const SwingQuantities& T = keys.L;
    const double k = smoothstep(st.k);
    SwingQuantities o;
    // A buffered baseball swing unwinds from the finish. Keep the load on
    // one revolution even as the changing grip takes it across half a turn.
    if (st.returnSeconds > 0) {
        return lerpQuantities(st.Q0, T, k);
    }
    for (const auto field : swingFields) {
        const double from = st.Q0.*field;
        const double to = (field == &SwingQuantities::a || field == &SwingQuantities::b)
                              ? nearTurn(T.*field, from)
                              : T.*field;
        o.*field = from + (to - from) * k;
    }
    return o;
}

/// The follow-through's times from its arc (the bat's speed at contact carried on: a cubic that starts with
/// it may not overshoot, slope <= 3).
void planStrike(const SwingTuning& swing, StrikePlan& st) {
    const double wb = (st.C.b - st.L.b) * st.mB / st.Tc; // deg/s at contact
    const double wa = (st.C.a - st.L.a) * swing.mA / st.Tc;
    double Tf = st.Tf0;
    if (st.F.b - st.C.b > 1) {
        Tf = std::min(Tf, 2.9 * (st.F.b - st.C.b) / std::max(1.0, wb));
    }
    st.Tf = std::max(0.06, Tf);
    st.sB = st.F.b - st.C.b > 1 ? wb * st.Tf / (st.F.b - st.C.b) : 0;
    st.sA = st.F.a - st.C.a > 1 ? std::min(2.9, wa * st.Tf / (st.F.a - st.C.a)) : 0;
}

const rig::AttachmentSpec& heldSpec(const Body& body) {
    return *body.held(Side::Right);
}

} // namespace

namespace detail {
Vec3 planeDirection(const SwingPlane& P, double al, double el) {
    const double ca = std::cos(al * swingDegToRad);
    const double sa = std::sin(al * swingDegToRad);
    const double ce = std::cos(el * swingDegToRad);
    const double se = std::sin(el * swingDegToRad);
    return {ce * (ca * P.a.x + sa * P.w.x) + se * P.n.x, ce * (ca * P.a.y + sa * P.w.y) + se * P.n.y,
            ce * (ca * P.a.z + sa * P.w.z) + se * P.n.z};
}
} // namespace detail

double swingPsi(const SwingTuning& swing, double aimDeg) {
    return 90 * smoothstep((std::abs(aimDeg - swing.aim.fwd) - 12) / 60);
}

SwingPlane swingPlane(const SwingTuning& swing, double aimDeg) {
    const double t = aimDeg * swingDegToRad;
    const Vec3 a{std::cos(t), std::sin(t), 0};
    const double ps = swingPsi(swing, aimDeg) * swingDegToRad;
    const Vec3 w =
        math::normalized(Vec3{0, 0, -1} * std::cos(ps) + Vec3{std::sin(t), -std::cos(t), 0} * std::sin(ps));
    return {a, w, math::cross(a, w), ps / swingDegToRad, aimDeg};
}

SwingKeysAt swingKeysFor(const SwingTuning& swing, double aimDeg, double charge, double two) {
    const SwingKeys& K = swing.keys;
    const SwingTuning::FamilyAim& A = swing.famAim;
    struct Entry {
        const SwingKeyFamily* keys;
        double aim;
    };
    std::array<Entry, 6> fs{
        {{&K.Sdown, A.Sdown}, {&K.G, A.G}, {&K.D, A.D}, {&K.H, A.H}, {&K.U, A.U}, {&K.Sup, A.Sup}}};
    std::stable_sort(fs.begin(), fs.end(), [](const Entry& x, const Entry& y) { return x.aim < y.aim; });
    std::size_t i = 0;
    while (i < fs.size() - 2 && aimDeg > fs[i + 1].aim) {
        ++i;
    }
    const Entry& f0 = fs[i];
    const Entry& f1 = fs[std::min(i + 1, fs.size() - 1)];
    const double t = &f0 == &f1 ? 0 : clamp((aimDeg - f0.aim) / (f1.aim - f0.aim), 0, 1);
    const auto mix = [&](const SwingQuantities SwingKeyFamily::* key) {
        return lerpQuantities(f0.keys->*key, f1.keys->*key, t);
    };
    return {lerpQuantities(mix(&SwingKeyFamily::load0), mix(&SwingKeyFamily::load1),
                           std::pow(clamp(charge, 0, 1), 0.8)),
            lerpQuantities(mix(&SwingKeyFamily::con1), mix(&SwingKeyFamily::con2), two),
            lerpQuantities(mix(&SwingKeyFamily::fin1), mix(&SwingKeyFamily::fin2), two)};
}

SwingQuantities swingStrikeAt(const SwingTuning& swing, const StrikePlan& st, double tSeconds) {
    const SwingQuantities& L = st.L;
    const SwingQuantities& C = st.C;
    const SwingQuantities& F = st.F;
    const double Tc = st.Tc;
    const double Tf = st.Tf;
    SwingQuantities o;
    const double t = tSeconds - st.D;
    const double u = clamp(t / Tc, 0, 1);
    const double v = clamp((t - Tc) / Tf, 0, 1);
    const bool pre = t < Tc;
    // The bat: accelerating to contact (fastest there), on with that speed, slowing to the finish.
    o.b = pre ? L.b + (C.b - L.b) * herm(u, 0, st.mB) : C.b + (F.b - C.b) * herm(v, st.sB, 0);
    // The hands: fastest at 0.61 of the way, at 0.6 of that at contact (the wrists release the bat).
    o.a = pre ? L.a + (C.a - L.a) * herm(u, 0, swing.mA) : C.a + (F.a - C.a) * herm(v, st.sA, 0);
    o.r = pre ? L.r + (C.r - L.r) * smoothstep(u) : C.r + (F.r - C.r) * smoothstep(v);
    // The bat drops into the plane over the first 0.55 of its arc - in it for the last 70-90 deg before
    // contact (M&N: the plane set from 70-95 deg before [M]) -, the hands to their contact height by 0.7 of
    // the time; both rise out of it through the follow-through (the wrap).
    const double prog = std::abs(C.b - L.b) > 1e-6 ? clamp((o.b - L.b) / (C.b - L.b), 0, 1) : u;
    o.eb = pre ? L.eb + (C.eb - L.eb) * smoothstep(prog / 0.55) : C.eb + (F.eb - C.eb) * smoothstep(v / 0.8);
    o.e = pre ? L.e + (C.e - L.e) * smoothstep(u / 0.7) : C.e + (F.e - C.e) * smoothstep(v);
    // The trunk and the weight: two overlapping minimum-jerk moves each, the pelvis ahead of the chest.
    const auto seq = [&](double SwingQuantities::* k, double T1, double t2) {
        return L.*k + (C.*k - L.*k) * minimumJerk(t / (T1 * Tc)) +
               (F.*k - C.*k) * minimumJerk((t - t2 * Tc) / (Tc + Tf - t2 * Tc));
    };
    for (const auto k :
         {&SwingQuantities::pel, &SwingQuantities::fl, &SwingQuantities::sh, &SwingQuantities::dr}) {
        o.*k = seq(k, 0.9, 0.6);
    }
    for (const auto k :
         {&SwingQuantities::ch, &SwingQuantities::fx, &SwingQuantities::fy, &SwingQuantities::fz}) {
        o.*k = seq(k, 1.1, 0.8);
    }
    return o;
}

std::optional<StrikePlan> swingStrikePlan(const SwingTuning& swing, const SwingState& st, double speed) {
    if (st.phase != SwingPhase::Wind || !st.Q) {
        return std::nullopt;
    }
    const double c = st.c;
    const double twT = smoothstep((c - swing.two[0]) / (swing.two[1] - swing.two[0]));
    const bool two = twT >= 0.5;
    const SwingKeysAt K = swingKeysFor(swing, st.aim, c, two ? 1 : 0);
    SwingQuantities L = *st.Q;
    while (L.b > K.C.b + 20) {
        L.b -= 360;
    }
    while (L.b <= K.C.b - 340) {
        L.b += 360;
    }
    while (L.a > K.C.a + 20) {
        L.a -= 360;
    }
    while (L.a <= K.C.a - 340) {
        L.a += 360;
    }
    const double arc = std::abs(K.C.b - L.b);
    const auto lc = [](const std::array<double, 2>& A, double x) { return A[0] + (A[1] - A[0]) * x; };
    const double sp = std::max(0.2, speed != 0 ? speed : swing.speed);
    const double mB = lc(swing.mB, c);
    StrikePlan o;
    o.L = L;
    o.C = K.C;
    o.F = K.F;
    o.two = two;
    o.cS = c;
    o.frame = st.aim;
    o.mB = mB;
    o.D = 0;
    o.Tc = clamp(arc * mB / lc(swing.wC, c), swing.Tc[0], swing.Tc[1]) / sp;
    o.Tf0 = (swing.Tf[0] + (swing.Tf[1] - swing.Tf[0]) * c) / sp;
    planStrike(swing, o);
    return o;
}

namespace {

/// The aim followed by a critically damped spring.
void followAim(const SwingTuning& P, SwingState& st, double aim, double dt) {
    const double wA = 1 / P.aim.tau;
    const int n = std::max(1, static_cast<int>(std::ceil(dt / 0.004)));
    const double h = dt / n;
    for (int i = 0; i < n; ++i) {
        st.aimV += (wA * wA * (aim - st.aim) - 2 * wA * st.aimV) * h;
        st.aim += st.aimV * h;
    }
}

/// A frame of a strike: its quantities, its contact and whether it hits.
void advanceStrike(const SwingTuning& P, SwingState& st, double t0, double dt, SwingEvents& ev) {
    const StrikePlan& sp = st.strike;
    st.tw += clamp((sp.two ? 1.0 : 0.0) - st.tw, -dt / P.twoStrike, dt / P.twoStrike);
    const double tC = sp.D + sp.Tc;
    if (t0 < tC && st.t >= tC) {
        SwingEvent e;
        e.kind = SwingEvent::Kind::Contact;
        e.c = sp.cS;
        e.two = sp.two;
        e.f = (tC - t0) / (st.t - t0);
        ev.add(e);
    }
    st.Q = swingStrikeAt(P, sp, st.t);
    st.active = st.t >= sp.D && st.Q->b - sp.C.b >= P.active[0] && st.Q->b - sp.C.b <= P.active[1];
}

void endStrike(const SwingTuning& P, SwingState& st, SwingEvents& ev) {
    st.phase = SwingPhase::Off;
    st.active = false;
    st.tOut = P.recover[0] + (P.recover[1] - P.recover[0]) * st.strike.cS;
    SwingEvent e;
    e.kind = SwingEvent::Kind::End;
    ev.add(e);
}

/// The overlay's weight. On release carry the current ramp into the strike. Spread only the unfinished
/// part of a tap over the approach, reaching the planned grip by the first active frame.
void rampWeight(const SwingTuning& P, SwingState& st, double dt) {
    if (st.phase == SwingPhase::Off) {
        st.z = std::max(0.0, st.z - dt / (st.tOut != 0 ? st.tOut : P.cancel));
    } else {
        double advance = dt / P.wIn;
        if (st.phase == SwingPhase::Strike && st.z < 1 && dt > 0) {
            // Leave up to one frame for the first active sweep's starting point.
            // Ease the rate up mid-approach so the wrist settles before the hit.
            const double approach = std::max(0.34 * st.strike.Tc, 0.44 * st.strike.Tc - dt);
            const double remaining = std::max(0.0, st.strike.D + approach - st.t);
            const double rate = 0.8 + 0.5 * smoothstep((st.t - st.strike.D) / (0.5 * approach));
            const double share = 1 - std::pow(remaining / (remaining + dt), rate);
            advance = std::max(advance, (1 - st.z) * share);
        }
        st.z = st.active ? 1 : std::min(1.0, st.z + advance);
    }
    st.w = smoothstep(st.z);
}

/// The state machine on a caller's clock: a full two-handed swing from the load, at the cue's times.
SwingEvents followCue(const SwingTuning& P, SwingState& st, const SwingInput& inp, double dt) {
    SwingEvents ev;
    const SwingCue& cue = *inp.cue;
    const bool striking = cue.striking && inp.allowed;
    if (st.phase == SwingPhase::Strike && (!striking || cue.number != st.cued)) {
        endStrike(P, st, ev);
    }
    if (striking && cue.number != st.cued) {
        // (a bat held or drawn back strikes from where it is, its ready motion carried on)
        const bool drawn = st.phase == SwingPhase::Wind && st.Q;
        st.cued = cue.number;
        st.windSeconds = drawn ? st.t : 0;
        st.phase = SwingPhase::Wind;
        st.runningStrike = false;
        st.returnSeconds = 0;
        st.c = st.k = 1;
        st.frame = st.aim = inp.aim;
        st.aimV = 0;
        if (!drawn) {
            st.Q = loadNow(P, st);
        }
        st.strike = *swingStrikePlan(P, st, 1);
        st.strike.Tc = cue.contactSeconds;
        st.strike.Tf0 = std::max(0.0, cue.endSeconds - cue.contactSeconds);
        planStrike(P, st.strike);
        st.contactB = st.strike.C.b;
        st.spin0 = st.strike.L.b;
        st.planPending = true;
        st.phase = SwingPhase::Strike;
        st.t = 0;
        SwingEvent e;
        e.kind = SwingEvent::Kind::Strike;
        e.c = st.strike.cS;
        e.two = st.strike.two;
        ev.add(e);
    }
    if (st.phase == SwingPhase::Strike) {
        const double t0 = st.t;
        st.t = std::max(t0, cue.seconds);
        advanceStrike(P, st, t0, dt, ev);
    } else if (cue.ready && inp.allowed) {
        if (st.phase == SwingPhase::Off) {
            const bool fromFinish = st.w > 1e-3 && st.Q;
            st.Q0 = fromFinish ? *st.Q : loadNow(P, st);
            st.phase = SwingPhase::Wind;
            st.t = st.k = 0;
            // (it comes back the way it went, and nothing hurries it)
            st.returnSeconds = fromFinish ? 1.8 * P.coil : P.coil;
        }
        followAim(P, st, inp.aim, dt);
        st.t += dt;
        st.windSeconds = st.t;
        st.c = 1;
        st.k = std::min(1.0, st.k + dt / st.returnSeconds);
        st.tw += clamp(1 - st.tw, 0.0, dt / P.twoT);
        st.frame = st.aim;
        st.Q = windQuantities(P, st);
    } else {
        if (st.phase == SwingPhase::Wind) {
            st.phase = SwingPhase::Off;
            st.tOut = P.cancel;
        }
        followAim(P, st, inp.aim, dt);
    }
    if (st.phase != SwingPhase::Strike) {
        st.active = false;
    }
    rampWeight(P, st, dt);
    return ev;
}

} // namespace

SwingEvents swingUpdate(const SwingTuning& P, SwingState& st, const SwingInput& inp, double dt) {
    if (inp.cue) {
        return followCue(P, st, inp, std::max(0.0, dt));
    }
    SwingEvents ev;
    const SwingTuning::Mode mode = inp.mode ? *inp.mode : P.mode;
    const double chT = std::max(0.05, inp.chargeSeconds != 0 ? inp.chargeSeconds : P.charge);
    const double spd = std::max(0.2, inp.speed != 0 ? inp.speed : P.speed);
    dt = std::max(0.0, dt);
    const bool held = inp.held;
    const bool press = held && !st.held;
    st.held = held;
    if (press) {
        st.buf = 0.25; // (a press during a strike: the next wind-up starts as it ends)
    }
    // The aim: followed by a critically damped spring while winding up (the load turns with it), latched by
    // the strike.
    if (st.phase != SwingPhase::Strike) {
        followAim(P, st, inp.aim, dt);
    }
    if (!inp.allowed && st.phase != SwingPhase::Off) {
        st.phase = SwingPhase::Off;
        st.tOut = P.cancel;
        SwingEvent e;
        e.kind = SwingEvent::Kind::End;
        e.cut = true;
        ev.add(e);
    }
    if (st.phase == SwingPhase::Off && inp.allowed && st.buf > 0 &&
        (held || mode == SwingTuning::Mode::Press)) {
        // (from a swing still fading out: from where it is - its quantities in its own frame, the aim taken
        // over there)
        if (st.w > 1e-3 && st.Q) {
            st.Q0 = *st.Q;
            st.aim = st.frame;
            st.aimV = 0;
        } else {
            st.c = 0;
            st.Q0 = loadNow(P, st);
        }
        st.returnSeconds = st.runningStrike && st.w > 1e-3 ? inp.setupSeconds : 0;
        st.runningStrike = false;
        st.phase = SwingPhase::Wind;
        st.t = 0;
        st.windSeconds = 0;
        st.c = 0;
        st.k = 0;
        st.buf = 0;
    }
    st.buf = std::max(0.0, st.buf - dt);
    if (st.phase == SwingPhase::Wind) {
        st.t += dt;
        st.c = std::min(1.0, st.c + dt / chT);
        const double coil = st.returnSeconds > 0   ? st.returnSeconds
                            : inp.setupSeconds > 0 ? std::min(P.coil, .12)
                                                   : P.coil;
        st.k = std::min(1.0, st.k + dt / coil);
        const double twT = smoothstep((st.c - P.two[0]) / (P.two[1] - P.two[0]));
        st.tw += clamp(twT - st.tw, -dt / P.twoT, dt / P.twoT);
        st.frame = st.aim;
        st.Q = windQuantities(P, st);
        const bool full = st.c >= 1;
        if (mode == SwingTuning::Mode::Press ? full && !held
                                             : !held || (mode == SwingTuning::Mode::Jump && full)) {
            // THE STRIKE: from where the wind-up is, toward this charge's contact and finish - after the
            // wait asked.
            // A quick tap can finish bringing the barrel back during the
            // turn. Plan the hit from the completed load, even on a tap.
            if (st.returnSeconds > 0 && inp.setupSeconds > 0 && st.k < 1) {
                st.Q = loadNow(P, st);
            }
            st.strike = *swingStrikePlan(P, st, spd);
            st.contactB = st.strike.C.b;
            const double wait = inp.waitSeconds ? *inp.waitSeconds : P.wait;
            st.strike.D = std::max(0., inp.setupSeconds) + clamp(inp.delaySeconds, 0, wait);
            st.runningStrike = inp.setupSeconds > 0;
            st.planPending = true;
            st.phase = SwingPhase::Strike;
            st.windSeconds = st.t;
            st.t = 0;
            st.spin0 = st.strike.L.b;
            SwingEvent e;
            e.kind = SwingEvent::Kind::Strike;
            e.c = st.strike.cS;
            e.two = st.strike.two;
            ev.add(e);
        }
    } else if (st.phase == SwingPhase::Strike) {
        const double t0 = st.t;
        st.t += dt;
        advanceStrike(P, st, t0, dt, ev);
        if (st.t >= st.strike.D + st.strike.Tc + st.strike.Tf) {
            endStrike(P, st, ev);
        }
    }
    if (st.phase != SwingPhase::Strike) {
        st.active = false;
    }
    rampWeight(P, st, dt);
    return ev;
}

std::optional<SwingReleasePlan> swingReleasePlan(const SwingTuning& swing, const SwingState& state,
                                                 const SwingInput& input, double dtSeconds,
                                                 std::optional<double> aim) {
    if (state.phase != SwingPhase::Wind && state.phase != SwingPhase::Off) {
        return std::nullopt;
    }
    SwingState s = state;
    SwingInput i = input;
    if (aim) {
        s.aim = *aim;
        s.aimV = 0;
        i.aim = *aim;
    }
    if (i.cue) {
        i.cue->striking = true;
        i.cue->number = s.cued + 1;
        i.cue->seconds = 0;
        i.allowed = true;
        swingUpdate(swing, s, i, dtSeconds);
        return SwingReleasePlan{s, 1};
    }
    int n = 1;
    if (s.phase == SwingPhase::Off) {
        s.held = false;
        SwingInput press = i;
        press.held = true;
        swingUpdate(swing, s, press, dtSeconds);
        n = 2;
        if (s.phase != SwingPhase::Wind) {
            return std::nullopt;
        }
    }
    SwingInput release = i;
    release.held = false;
    swingUpdate(swing, s, release, dtSeconds);
    // (mode press: the rest of the charge comes first)
    const bool press = (input.mode ? *input.mode : swing.mode) == SwingTuning::Mode::Press;
    for (; press && dtSeconds > 0 && s.phase == SwingPhase::Wind; ++n) {
        swingUpdate(swing, s, release, dtSeconds);
    }
    if (s.phase != SwingPhase::Strike) {
        return std::nullopt;
    }
    return SwingReleasePlan{s, n};
}

SwingBatPlan swingPlanBat(const Body& body, const SwingTuning& swing, const StrikePlan& plan, double tSeconds,
                          const SwingFrame& fr) {
    const SwingQuantities Qx = swingStrikeAt(swing, plan, tSeconds);
    const SwingPlane P = swingPlane(swing, plan.frame);
    const double S = fr.S;
    const auto M = [&](Vec3 v) { return math::rotate(fr.Rh, v); };
    const Vec3 C = (fr.C0 + M({Qx.sh, -Qx.dr, 0}) * (S * fr.standK)) + fr.v * tSeconds;
    const Vec3 G = (C + M(planeDirection(P, Qx.a, Qx.e)) * (Qx.r * S)) + M(P.n) * (-swing.drop * S);
    const Vec3 d = math::normalized(M(planeDirection(P, Qx.b, Qx.eb)));
    const rig::AttachmentSpec& item = heldSpec(body);
    const Vec3 knob = math::madd(G, d, -item.gripAtCm * S);
    const double db = Qx.b - plan.C.b;
    return {math::madd(knob, d, swing.hit[0] * S),
            math::madd(knob, d, item.lengthCm * S),
            math::madd(G, d, swing.cop * S),
            knob,
            d,
            tSeconds >= plan.D && db >= swing.active[0] && db <= swing.active[1]};
}

void swingGroundPlan(const Body& body, const SwingTuning& swing, StrikePlan& st, const SwingFrame& fr,
                     double groundY, std::optional<math::ObliqueProjection> projection) {
    const double py = projection ? projection->shearY : 0.4;
    const SwingQuantities F0 = st.F;
    SwingFrame f0 = fr;
    f0.v = {0, 0, 0};
    for (const double f : {1.0, 0.85, 0.7, 0.55, 0.4, 0.25, 0.1}) {
        st.F = lerpQuantities(st.C, F0, f);
        planStrike(swing, st);
        bool ok = true;
        for (const double v : {0.15, 0.3, 0.5, 0.7, 0.85, 1.0}) {
            const Vec3 t = swingPlanBat(body, swing, st, st.D + st.Tc + v * st.Tf, f0).b;
            if (t.y - py * t.z > groundY - 2) {
                ok = false;
                break;
            }
        }
        if (ok) {
            return;
        }
    }
}

std::optional<SwingBat> swingBat(const Body& body, const SwingTuning& swing, const Solved& r) {
    const int h = body.heldIndex(Side::Right);
    if (h < 0) {
        return std::nullopt;
    }
    const rig::AttachmentState& b = r.attachments[static_cast<std::size_t>(h)];
    const double S = r.unitsPerCm;
    const Vec3 d = b.direction;
    return SwingBat{b.start, b.grip, math::madd(b.grip, d, swing.cop * S),
                    b.end,   d,      math::madd(b.start, d, swing.hit[0] * S)};
}

} // namespace prkos::biped
