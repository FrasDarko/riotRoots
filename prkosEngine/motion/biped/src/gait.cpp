#include "prkos/motion/biped/gait.hpp"

#include "common.hpp"
#include "follow.hpp"
#include "gaitSetup.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/math/quaternion.hpp"
#include "prkos/motion/rig/ik.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>

namespace prkos::biped {

using math::Quat;
using math::smoothstep;
using math::Vec2;
using math::Vec3;

namespace {

constexpr double pi = std::numbers::pi;
constexpr double d2r = detail::degToRad;
constexpr double infinity = std::numeric_limits<double>::infinity();

std::array<double, 2> rot2(double x, double y, double a) {
    return {x * std::cos(a) - y * std::sin(a), x * std::sin(a) + y * std::cos(a)};
}

double sideSign(Side s) {
    return s == Side::Right ? 1 : -1;
}

/// The least of the ground and the ground ahead raised by `k` per unit of distance over `reach` around x
/// (a grid fixed in the world, and the window's two ends between its points): the floor a swing and a
/// footprint must stay above. `probe(x)` is the ground below x or none. Prototype: `envelopeAt(S, probe, x)`.
template <typename Probe>
double envelopeAt(const Tuning::Gait::Foothold& fh, double unitsPerCm, const Probe& probe, double x) {
    const double step = fh.every * unitsPerCm;
    const double reach = fh.reach * unitsPerCm;
    const std::optional<double> g0 = probe(x);
    double m = g0 ? *g0 : infinity;
    for (double i = std::ceil((x - reach) / step), i1 = std::floor((x + reach) / step); i <= i1; i++) {
        const double xi = i * step;
        const std::optional<double> g = probe(xi);
        if (g) {
            m = std::min(m, *g + fh.k * std::abs(xi - x));
        }
    }
    for (const double xe : {x - reach, x + reach}) {
        const double i = std::floor(xe / step);
        const std::optional<double> ga = probe(i * step);
        const std::optional<double> gb = probe((i + 1) * step);
        if (ga && gb) {
            m = std::min(m, *ga + (*gb - *ga) * (xe / step - i) + fh.k * reach);
        }
    }
    return m;
}

/// The footprint for a heel whose nominal place is hx: good when heel and ball are on the ground, the
/// slope between them within `maxSlope` and `maxFall`, the foot's line nowhere below the envelope by more
/// than `bump` and the ground under the mid-foot and the toe tip at most `drop` below it; the shifts tried in
/// turn
/// (`prefer`, last frame's, first). `fixed`: no search. Nowhere good: at hx, the slope clamped, resting on
/// the sole point that meets the ground first. Prototype: `footholdAt(S, dir, probe, hx, fixed, fallbackY,
/// prefer)`.
template <typename Probe>
Foothold footholdAt(const Tuning::Gait::Foothold& fh, double unitsPerCm, double dir, const Probe& probe,
                    double hx, bool fixed, double fallbackY, std::optional<double> prefer) {
    const double S = unitsPerCm;
    const auto at = [&](double h, double d) { return probe(h + dir * d * S); };
    const auto tryShift = [&](double o) -> std::optional<Foothold> {
        const double h = hx + dir * o * S;
        const std::optional<double> gh = at(h, 0);
        const std::optional<double> gb = at(h, 18.4);
        if (!gh || !gb) {
            return std::nullopt;
        }
        const double sl = std::atan2(*gh - *gb, 18.4 * S) * 180 / pi;
        if (sl > fh.maxSlope || sl < -fh.maxFall) {
            return std::nullopt;
        }
        const auto line = [&](double d) { return *gh + (*gb - *gh) * d / 18.4; };
        if (!fixed) {
            for (const double d : {0.0, 9.0, 18.4, 26.3}) {
                if (envelopeAt(fh, S, probe, h + dir * d * S) < line(d) - fh.bump * S) {
                    return std::nullopt;
                }
            }
            // The toes push off: ground under the mid-foot and the toe tip, not an overhang.
            for (const double d : {9.0, 26.3}) {
                const std::optional<double> g = at(h, d);
                if (!g || *g > line(d) + fh.drop * S) {
                    return std::nullopt;
                }
            }
        }
        return Foothold{h, *gh, sl, o};
    };
    if (fixed) {
        if (std::optional<Foothold> f = tryShift(0)) {
            return *f;
        }
    } else {
        if (prefer) {
            if (std::optional<Foothold> f = tryShift(*prefer)) {
                return *f;
            }
        }
        for (const double o : fh.shifts) {
            if (prefer && o == *prefer) {
                continue;
            }
            if (std::optional<Foothold> f = tryShift(o)) {
                return *f;
            }
        }
    }
    // Nowhere good: at the nominal place, the foot's slope clamped, on whichever of heel, mid-foot, ball and
    // toe tip meets the ground first (y down: the line's heel height is the least g(d) + tan(slope) d).
    std::array<std::array<double, 2>, 4> gs{};
    std::size_t count = 0;
    for (const double d : {0.0, 9.0, 18.4, 26.3}) {
        if (const std::optional<double> g = at(hx, d)) {
            gs[count++] = {d, *g};
        }
    }
    if (count == 0) {
        return {hx, fallbackY, 0, std::nullopt};
    }
    const std::optional<double> g0 = at(hx, 0);
    const std::optional<double> g1 = at(hx, 18.4);
    const double raw = g0 && g1 ? std::atan2(*g0 - *g1, 18.4 * S) * 180 / pi : 0;
    const double sl = std::max(-fh.maxFall, std::min(fh.maxSlope, raw));
    const double tn = std::tan(sl * pi / 180);
    double y = infinity;
    for (std::size_t k = 0; k < count; ++k) {
        y = std::min(y, gs[k][1] + tn * gs[k][0] * S);
    }
    return {hx, y, sl, std::nullopt};
}

/// The ground asked at most once per quarter centimetre and frame (the probe is a pure function of its
/// key, so a slot another key takes is asked again).
class ProbeCache {
public:
    template <typename Ask> std::optional<double> get(std::int64_t key, const Ask& ask) {
        const std::size_t slot = static_cast<std::size_t>(key) % size;
        if (state_[slot] != 0 && keys_[slot] == key) {
            return state_[slot] == 1 ? std::optional(values_[slot]) : std::nullopt;
        }
        const std::optional<double> g = ask();
        keys_[slot] = key;
        values_[slot] = g ? *g : 0;
        state_[slot] = g ? 1 : 2;
        return g;
    }

private:
    static constexpr std::size_t size = 1024;
    std::array<std::int64_t, size> keys_{};
    std::array<double, size> values_{};
    std::array<std::uint8_t, size> state_{};
};

/// The ledge test's answers this frame by its rounded key: the first heel x asked under a key answers for
/// the key, as in the prototype.
class LedgeMemo {
public:
    template <typename Ask> bool get(double key, const Ask& ask) {
        for (std::size_t i = 0; i < count_; ++i) {
            if (entries_[i].first == key) {
                return entries_[i].second;
            }
        }
        const bool res = ask();
        if (count_ < entries_.size()) {
            entries_[count_++] = {key, res};
        }
        return res;
    }

private:
    std::array<std::pair<double, bool>, 64> entries_{};
    std::size_t count_ = 0;
};

/// A planted foot's ankle as it rolls: its place, pitch (deg, toes up +), the toes' bend and the pivot.
struct StanceFoot {
    Vec3 ankle{};
    double pitch = 0;
    double toe = 0;
    FootPivot pivot = FootPivot::None;
};

/// A swing this frame: the foot's pitch, the leg's angles [thigh, shank] from the vertical, its sideways
/// offset and the predicted footprint's shift. Prototype: the swing's `res`.
struct SwingPlan {
    double pitch = 0;
    std::array<double, 2> ang{};
    Vec3 zoff{};
    std::optional<double> offDx{};
};

/// One leg this frame. Prototype: `info[s]`.
struct LegFrame {
    bool swing = false;
    double u = 0; ///< A stance's progress.
    SwingPlan plan{};
};

/// The ankle's lowest place a swing may take and the ankle angle it uses. Prototype: `clearSwing`'s result.
struct Clearance {
    double y = 0;
    double rel = 0;
};

/// One call of `gait`: the frame's setup and the stages that use it. Prototype: the body of `gait`.
class GaitFrame {
public:
    GaitFrame(const Body& body, const Tuning& tuning, GaitState& state, const GaitInput& input)
        : body_(body), tuning_(tuning), G(tuning.gait), st(state), in(input), S(body.unitsPerCm()) {}

    Pose run() {
        setUp();
        footEvents();
        upperBody();
        pelvisHeight();
        legs();
        footRotations();
        grip();
        return pose;
    }

private:
    const Body& body_;
    const Tuning& tuning_;
    const Tuning::Gait& G;
    GaitState& st;
    const GaitInput& in;
    const double S;

    double dir = 1;
    double vx = 0;
    double v = 0;
    double dt = 0;
    detail::ModeSetup Pw;
    detail::ModeSetup Pr;
    detail::ModeSetup P;
    double runK = 0;
    bool running = false;
    double Lu = 0;
    double duty = 0;
    double g = 0;
    double lean = 0;
    double lowK = 0;
    double alpha = 0;
    double toeOff = 0;
    SolveOptions fo;
    Pose tpl;
    Quat Rw;
    Vec3 fwd;
    Vec3 right;
    Vec3 up;
    double ankleH = 0;
    double T = 0;
    double Lsh = 0;
    double yShift = 0;
    double dropMax = infinity;
    ProbeCache cache;
    LedgeMemo ledgeMemo;
    std::array<rig::JointParams, rig::maxBones> j{};
    std::array<Vec3, 2> targets{};
    std::array<double, 2> pitch{};
    std::array<LegFrame, 2> info{};
    double stanceR = 0;
    double stanceL = 0;
    bool touched = false;
    double gMix = 0;
    double rootY0 = 0;
    Pose pose;
    Solved r1;

    GaitFoot& foot(Side s) {
        return st.feet[index(s)];
    }

    // ---- the ground ----------------------------------------------------------------------------------

    /// The ground below x (y down), asked of `in.ground` at the nearest quarter centimetre; flat at the
    /// reference ground without one or in the air. Prototype: `probe`.
    std::optional<double> probe(double x) {
        if (in.air || !in.ground) {
            return *st.groundY;
        }
        const double key = detail::roundHalfUp(x * 4 / S);
        return cache.get(static_cast<std::int64_t>(key), [&]() -> std::optional<double> {
            std::optional<double> gy = (*in.ground)(key * S / 4, *st.groundY);
            if (gy && !std::isfinite(*gy)) {
                gy.reset();
            }
            return gy;
        });
    }

    double envelope(double x) {
        return envelopeAt(G.foothold, S, [this](double xx) { return probe(xx); }, x);
    }

    /// A footprint past a ledge - a drop of more than `stepDown` between the box and it, the ground walked in
    /// 2-unit steps - stays on her level. Prototype: `ledgeBefore`.
    bool ledgeBefore(double hx) {
        if (!(dropMax < infinity) || in.air || !in.ground) {
            return false;
        }
        return ledgeMemo.get(detail::roundHalfUp(hx), [&] {
            double yy = *st.groundY;
            bool res = false;
            const double n = std::ceil(std::abs(hx - in.x) / 2);
            for (double k = 1; k <= n && !res; k++) {
                const std::optional<double> gy = (*in.ground)(in.x + (hx - in.x) * k / n, yy);
                if (!gy || *gy - yy > dropMax) {
                    res = true;
                } else {
                    yy = *gy;
                }
            }
            return res;
        });
    }

    Foothold foothold(double hx, std::optional<double> prefer) {
        if (ledgeBefore(hx + dir * 26 * S)) {
            return {hx, *st.groundY, 0, std::nullopt};
        }
        return footholdAt(
            G.foothold, S, dir, [this](double xx) { return probe(xx); }, hx, false, *st.groundY, prefer);
    }

    Foothold holdFixed(double hx) {
        if (ledgeBefore(hx + dir * 26 * S)) {
            return {hx, *st.groundY, 0, std::nullopt};
        }
        return footholdAt(
            G.foothold, S, dir, [this](double xx) { return probe(xx); }, hx, true, *st.groundY, std::nullopt);
    }

    /// The foot's print on a foothold: stepped out sideways by the step width. Prototype: `printOf`.
    void setPrint(Side s, const Foothold& fh) {
        GaitFoot& f = foot(s);
        f.footprint = Vec3{fh.x, fh.y, 0} + right * (sideSign(s) * P.stepWidth * S);
        f.slopeDeg = fh.slopeDeg;
    }

    // ---- the foot ------------------------------------------------------------------------------------

    /// The foot in the facing frame (cm, from the ankle): rotating it by a pitch a (toes up +) about a
    /// contact point Pt: ankle = Pt + rot(a) rel. Prototype: `place`.
    Vec3 place(Vec3 pt, std::array<double, 2> rel, double a) const {
        const std::array<double, 2> r2 = rot2(rel[0], rel[1], a);
        return pt + (fwd * (r2[0] * S) + up * (r2[1] * S));
    }

    /// The lowest the ankle may be with the foot at pitch a (rad), the ankle at world x ax: every sole point
    /// (heel, ball, toe tip; the toes bent up by `toe` deg about the first MTP joint) on or above the
    /// envelope. Prototype: `floorAt`.
    double floorAt(double ax, double a, double toe) {
        double m = infinity;
        const auto point = [&](double x0, double y0) {
            const std::array<double, 2> r = rot2(x0, y0, a);
            m = std::min(m, envelope(ax + dir * r[0] * S) + r[1] * S);
        };
        if (toe != 0 && !std::isnan(toe)) {
            const std::array<double, 2> b = rot2(0, -2, toe * d2r);
            const std::array<double, 2> t = rot2(7.9, -2, toe * d2r);
            point(-6, -6.7);
            point(12.4 + b[0], -4.7 + b[1]);
            point(12.4 + t[0], -4.7 + t[1]);
        } else {
            point(-6, -6.7);
            point(12.4, -6.7);
            point(20.3, -6.7);
        }
        return m + yShift;
    }

    /// A swing foot clears the floor by dorsiflexing first, up to the foot's limit, and only then by raising
    /// the ankle (`shank`: the shank's angle, `rel0` the planned ankle angle, `kb`/`pk`: the blend into the
    /// world pitch pk before contact; `fix`: that ankle angle, the ankle only raised). Prototype:
    /// `clearSwing`.
    Clearance clearSwing(Side s, double ax, double ay, double shank, double rel0, double kb, double pk,
                         double toe, std::optional<double> fix = std::nullopt) {
        const double lim = body_.bone(sided(FootR, s)).dof->a.maxDeg - 2;
        const double u = foot(s).swingU;
        const double over = in.swingOverCm * S * smoothstep(u / 0.2) * (1 - smoothstep((u - 0.7) / 0.3));
        const auto lowFor = [&](double ra) {
            return floorAt(ax, ((1 - kb) * (shank + ra) + kb * pk) * d2r, toe) - over;
        };
        if (fix) {
            return {lowFor(*fix), *fix};
        }
        const double low = lowFor(rel0);
        if (ay <= low + 1e-4 || kb >= 1 || rel0 >= lim) {
            return {low, rel0};
        }
        // The floor over the angle is one hump: its top found first (golden section).
        double a0 = rel0;
        double a1 = lim;
        for (int k = 0; k < 16; ++k) {
            const double m0 = a1 - 0.618 * (a1 - a0);
            const double m1 = a0 + 0.618 * (a1 - a0);
            if (lowFor(m0) >= lowFor(m1)) {
                a1 = m1;
            } else {
                a0 = m0;
            }
        }
        double relP = (a0 + a1) / 2;
        double lowP = lowFor(relP);
        if (low >= lowP) {
            relP = rel0;
            lowP = low;
        }
        if (lowFor(lim) > lowP) {
            relP = lim;
            lowP = lowFor(lim);
        }
        if (lowP < ay) {
            return {lowP, relP};
        }
        double lo = rel0;
        double hi = relP;
        for (int k = 0; k < 12; ++k) {
            const double m = (lo + hi) / 2;
            if (lowFor(m) >= ay) {
                hi = m;
            } else {
                lo = m;
            }
        }
        return {lowFor(hi), hi};
    }

    /// The heel's flat place for a touchdown whose hip was at hx: the ankle lands at hx + ahead.
    double heelFor(double hx) const {
        return alpha >= 0 ? hx + dir * (P.ahead - P.strikeRel[0] * S)
                          : hx + dir * (P.ahead - P.strikeRel[0] * S - 18.4 * S);
    }

    /// Stance: the contact rolls heel -> flat -> ball (about the first MTP joint) -> toe tip (Perry's
    /// rockers); the heel rises by the larger of the scheduled rise and `extra`; on a slope the whole foot
    /// turns by the footprint's slope about the heel. Prototype: `stanceFoot(f, u, extra)`.
    StanceFoot stanceFoot(Vec3 fp, double slope, double u, double extra) const {
        const Vec3 h0 = yShift != 0 && !std::isnan(yShift) ? Vec3{fp.x, fp.y + yShift, fp.z} : fp;
        const double sl = slope;
        const double a1 = alpha > 0 && u < P.heelRocker ? alpha * (1 - smoothstep(u / P.heelRocker)) : 0;
        const double sched = u < P.heelOff ? 0 : toeOff * smoothstep((u - P.heelOff) / (1 - P.heelOff));
        // A forefoot strike lowers the heel over 30 % [D].
        const double fore = alpha < 0 ? -alpha * (1 - smoothstep(u / 0.3)) : 0;
        // The heel rocker's toes-up pitch counts as a negative heel rise.
        const double th = std::max({sched, extra, fore}) - a1;
        const double tm = P.toeMax;
        if (th < 0) {
            return {place(h0, {6, 6.7}, (sl - th) * d2r), sl - th, 0, FootPivot::Heel};
        }
        if (th > 0 && th <= tm) {
            return {place(place(h0, {18.4, 2}, sl * d2r), {-12.4, 4.7}, (sl - th) * d2r), sl - th, th,
                    FootPivot::Ball};
        }
        if (th > tm) {
            const Vec3 tip = place(h0, {26.3, 0}, sl * d2r);
            const std::array<double, 2> b = rot2(-7.9, 2, -(th - tm) * d2r);
            const std::array<double, 2> a = rot2(-12.4, 4.7, -th * d2r);
            return {place(tip, {b[0] + a[0], b[1] + a[1]}, sl * d2r), sl - th, tm, FootPivot::Tip};
        }
        return {place(h0, {6, 6.7}, sl * d2r), sl, 0, FootPivot::Ball};
    }

    StanceFoot stanceOf(Side s, double extra) const {
        const GaitFoot& f = st.feet[index(s)];
        return stanceFoot(f.footprint, f.slopeDeg, info[index(s)].u, extra);
    }

    void applyStance(Side s, const StanceFoot& res) {
        GaitFoot& f = foot(s);
        targets[index(s)] = res.ankle;
        pitch[index(s)] = res.pitch;
        f.ankle = res.ankle;
        f.toeDeg = res.toe;
        f.pivot = res.pivot;
    }

    // ---- the stages --------------------------------------------------------------------------------

    /// The modes' setups and their mix, the phase by the distance travelled, the lean by the filtered
    /// acceleration (Kugler & Janshen 2010), the template and the ground.
    void setUp() {
        const double yaw = in.yawDeg;
        dir = std::cos(yaw * pi / 180) >= 0 ? 1 : -1;
        vx = in.vx;
        v = std::abs(vx) * 0.01 / S; // world units -> m/s: 1 unit = 1 / S cm
        dt = in.dtSeconds;
        if (!st.runK) {
            st.runTarget = v > (G.switchUp + G.switchDown) / 2 ? 1 : 0;
            st.runK = st.runTarget;
        }
        // Each setup within its mode's range; crouched, the walk's setup bent.
        const double ck = std::max(0.0, std::min(1.0, in.crouch));
        Pw = detail::modeSetup(body_, tuning_, std::min(v, G.switchUp + 0.4), false, ck);
        Pr = detail::modeSetup(body_, tuning_, std::max(v, G.switchDown - 0.4), true, 0);
        P = detail::mixSetup(Pw, Pr, *st.runK);
        runK = *st.runK;
        running = runK >= 0.5;
        Lu = P.Lu * (1 - G.downhill.shorter * st.downhill);
        duty = P.duty;
        alpha = P.alpha;
        toeOff = P.toeOff;
        const double dx = st.x ? in.x - *st.x : 0;
        st.x = in.x;
        const double dPh = std::abs(dx) / std::max(1e-6, Lu);
        st.phase = std::fmod(st.phase + dPh, 1);
        st.runK = st.runTarget > runK ? std::min(st.runTarget, runK + 2 * dPh)
                                      : std::max(st.runTarget, runK - 2 * dPh); // one step
        // The filtered acceleration -> the lean.
        const double ax = dt > 0 && st.vx ? (vx - *st.vx) / dt : 0;
        st.vx = vx;
        st.accel = st.accel + (ax - st.accel) * (dt > 0 ? 1 - std::exp(-dt / G.accTau) : 0);
        g = 981 * S;
        const double fwdMax = G.leanFwd[0] + (G.leanFwd[1] - G.leanFwd[0]) * runK;
        const double accLean =
            std::max(-G.leanBack, std::min(std::max(0.0, fwdMax - P.lean),
                                           G.accTrunk * std::atan(st.accel * dir / g) / d2r));
        const double leanT = P.lean + accLean;
        if (!st.lean || !(dt > 0)) {
            st.lean = leanT;
            st.leanV = 0;
        } else {
            detail::followCritically(*st.lean, st.leanV, leanT, G.leanOmega, dt);
        }
        lean = *st.lean + (in.brake ? in.brake->leanDeg : 0); // a stop's absorption
        // The template: the standing pose (the upper body from base), for the ankle height and the facing.
        j = in.base ? *in.base : namedPose("stand");
        fo = SolveOptions{.cheat = in.cheat};
        Pose standing;
        standing.joints = j;
        standing.yawDeg = yaw;
        tpl = grounded(body_, standing, in.x, in.y, fo);
        const Solved rt = solve(body_, tpl, fo);
        Rw = rt.worldRotation;
        fwd = math::rotate(Rw, {1, 0, 0});
        right = math::rotate(Rw, {0, 0, 1});
        up = math::rotate(Rw, {0, 1, 0});
        ankleH = in.y - rt.bones[ShankR].end.y; // the ankle's height above the ground when flat
        T = math::length(body_.bone(ShankR).at);
        Lsh = math::length(body_.bone(ShankR).to);
        // The terrain: footprints and the reference ground are kept without the air's shift; in the air
        // the gait's feet move with the body.
        if (!in.air || !st.groundY) {
            st.groundY = in.y;
        }
        yShift = in.air ? in.y - *st.groundY : 0;
        dropMax = in.stepDown ? *in.stepDown : infinity;
    }

    /// The feet's events per leg: a stance ends at toe-off, a swing at contact (the phase wraps), where the
    /// swing's last prediction put it; a swing follows the measured angles through its keys, the walk's and
    /// the run's mixed, and predicts its footprint from the current speed (Johansen 2009).
    void footEvents() {
        for (const Side s : sides) {
            const std::size_t i = index(s);
            GaitFoot& f = st.feet[i];
            const double p = std::fmod(st.phase + (s == Side::Right ? 0 : 0.5), 1);
            const double side = sideSign(s);
            const bool wrapped = f.phase && p < *f.phase - 0.5;
            f.landed = false;
            if (!f.initialised) {
                f.initialised = true;
                f.stance = p < duty;
                f.liftPhase = duty;
                if (f.stance) {
                    setPrint(s, foothold(heelFor(in.x - dir * p * Lu), std::nullopt));
                    f.extraDeg = 0;
                }
            } else if (f.stance && p >= duty && !wrapped) { // toe-off
                f.stance = false;
                f.liftPhase = p;
                f.swingU0 = 0;
            } else if (!f.stance && wrapped) { // contact
                // On the place the swing ended on: its last prediction, as far as the swing followed it.
                f.stance = true;
                f.extraDeg = 0;
                touched = true;
                f.landed = true;
                f.liftWorld.reset();
                f.liftOffset.reset();
                const std::optional<double> xc =
                    f.nominalX && f.shiftX ? std::optional(*f.nominalX + *f.shiftX) : std::nullopt;
                if (f.predicted) {
                    setPrint(s, !xc || std::abs(*xc - f.predicted->x) < 0.25 * S ? *f.predicted
                                                                                 : holdFixed(*xc));
                } else {
                    setPrint(s, foothold(heelFor(in.x - dir * p * Lu), std::nullopt));
                }
                f.nominalX.reset();
                f.shiftX.reset();
                f.predictedY.reset();
            }
            f.phase = p;
            if (f.stance) {
                const double u = std::min(1.0, p / duty);
                info[i] = {false, u, {}};
                const StanceFoot res = stanceFoot(f.footprint, f.slopeDeg, u, f.extraDeg);
                (s == Side::Right ? stanceR : stanceL) = std::sin(pi * u);
                f.ankle = res.ankle;
                f.toeDeg = res.toe;
                f.pivot = res.pivot;
                targets[i] = res.ankle;
                pitch[i] = res.pitch;
                continue;
            }
            // A swing that starts part way (a leg already forward): from its own angles at u0 on through
            // the keys after it.
            const double u0 = f.swingU0;
            const double u =
                p >= f.liftPhase
                    ? std::min(1.0, u0 + (1 - u0) * (p - f.liftPhase) / std::max(1e-6, 1 - f.liftPhase))
                    : 1;
            // The swing, driven by the measured angles through its keys: lift-off (the stance leg's last
            // angles), the peak knee flexion, the knee drive, contact.
            const std::array<double, 2> a0 =
                f.liftAngles ? *f.liftAngles : std::array<double, 2>{P.ic[0], P.ic[1]};
            const auto curve = [&](const detail::ModeSetup& m) {
                std::array<detail::HermiteKey, 6> keys{};
                std::size_t n = 0;
                keys[n++] = {u0, a0[0], a0[1]};
                const detail::HermiteKey peak{m.sp[2], m.sp[0], m.sp[0] - m.sp[1]};
                if (peak[0] > u0 + 0.04) {
                    keys[n++] = peak;
                }
                for (std::size_t k = 0; k < m.keyCount; ++k) {
                    if (m.keys[k][0] > u0 + 0.04) {
                        keys[n++] = m.keys[k];
                    }
                }
                keys[n++] = {1, m.ic[0], m.ic[1]};
                return detail::hermiteKeys(std::span<const detail::HermiteKey>(keys.data(), n), u);
            };
            const std::array<double, 2> aw = curve(Pw);
            const std::array<double, 2> ar = curve(Pr);
            SwingPlan plan;
            plan.ang = {aw[0] + (ar[0] - aw[0]) * runK, aw[1] + (ar[1] - aw[1]) * runK};
            plan.pitch = u < 0.5 ? -toeOff * (1 - smoothstep(u / 0.5)) : alpha * smoothstep((u - 0.5) / 0.5);
            plan.zoff = right * (side * P.stepWidth * S);
            // The next footprint, predicted from the current speed every frame; the swing ends on it.
            // (down a slope it comes down nearer to her: that far ahead the ground is out of reach)
            const double nom = heelFor(in.x + dir * (1 - p) * Lu);
            const Foothold pr = foothold(nom - dir * G.downhill.nearerCm * st.downhill * S,
                                         f.predicted ? f.predicted->shiftCm : std::nullopt);
            f.predicted = pr;
            plan.pitch += pr.slopeDeg * smoothstep((u - 0.5) / 0.5);
            // The shift and the height followed by critically damped springs.
            const double dxT = (pr.x - nom) * smoothstep(u);
            if (!f.shiftX || !(dt > 0)) {
                f.shiftX = dxT;
                f.shiftV = 0;
            } else {
                detail::followCritically(*f.shiftX, f.shiftV, dxT, G.predOmega, dt);
            }
            if (!f.predictedY || !(dt > 0)) {
                f.predictedY = pr.y;
                f.predictedV = 0;
            } else {
                detail::followCritically(*f.predictedY, f.predictedV, pr.y, G.predOmega, dt);
            }
            f.nominalX = nom;
            plan.offDx = *f.shiftX;
            f.swingU = u;
            info[i] = {true, 0, plan};
            f.ankle.reset();
            f.toeDeg = 0;
            f.pivot = FootPivot::None;
            pitch[i] = plan.pitch;
        }
        // The mode switches only at a contact (hysteresis); well outside a mode's range at once.
        if (touched) {
            st.runTarget = st.runTarget != 0 ? (v > G.switchDown ? 1 : 0) : (v > G.switchUp ? 1 : 0);
        }
        if (v > G.switchUp + 0.4) {
            st.runTarget = 1;
        } else if (v < G.switchDown - 0.4) {
            st.runTarget = 0;
        }
    }

    /// The pelvis's rotation, obliquity and tilt as waves over the cycle, the lean (30 % pelvis, 70 %
    /// spine), the lumbar compensation (Schache 2002), the thorax's rotation, the arms (1:1 with the stride,
    /// Wagenaar & van Emmerik 2000; the elbow, Kahn 2019) and the bat carried.
    void upperBody() {
        const double pR = st.phase;
        const double pyaw = P.yawA * std::cos(2 * pi * (pR - P.yawPhase));
        const double obl = -P.obl * std::cos(2 * pi * (pR - P.oblPhase));
        const double tiltWave = P.tiltWave * std::cos(4 * pi * pR);
        // Running: the trunk pitches twice per stride, most flexed at mid-stance.
        const double trunkWave = P.trunkWave * std::cos(4 * pi * (pR - duty / 2));
        j[Pelvis].x += 0.3 * lean + P.tilt + tiltWave;
        j[Pelvis].y += obl;
        j[Pelvis].z += pyaw;
        // A start from a drawn pose: the pelvis from the angles it had, into the gait's over pelvisIn s.
        if (st.pelvisFrom) {
            st.pelvisSeconds = st.pelvisSeconds + dt;
            const double u = std::min(1.0, st.pelvisSeconds / G.pelvisIn);
            const double w = u * u * (3 - 2 * u);
            const rig::JointParams a = *st.pelvisFrom;
            const rig::JointParams b = j[Pelvis];
            j[Pelvis] = {a.x + (b.x - a.x) * w, a.y + (b.y - a.y) * w, a.z + (b.z - a.z) * w};
            if (u >= 1) {
                st.pelvisFrom.reset();
            }
        }
        j[Spine1].x += -(P.tilt + 0.84 * tiltWave) + 0.3 * lean;
        j[Spine2].x += 0.25 * lean + 0.6 * trunkWave;
        j[Spine3].x += 0.15 * lean + 0.4 * trunkWave;
        j[Spine1].y += -0.5 * obl;
        j[Spine2].y += -0.3 * obl;
        // The thorax's rotation in space, the twist against the pelvis mostly mid-thoracic; the neck takes
        // it back but for the head's share.
        const double thYaw = P.thA * std::cos(2 * pi * (pR - P.thPhase));
        const double tw = thYaw - pyaw;
        j[Spine1].z += 0.15 * tw;
        j[Spine2].z += 0.5 * tw;
        j[Spine3].z += 0.35 * tw;
        j[Neck].x += -0.6 * lean + G.drive.neck * P.drive;
        j[Neck].z += -(1 - P.headShare) * thYaw;
        // The bat carried low at speed: k from its speeds, followed in tau s.
        const Tuning::Gait::BatLow& bl = G.batLow;
        const double lowT = runK * smoothstep((v - bl.v[0]) / (bl.v[1] - bl.v[0]));
        st.batLow = !st.batLow ? lowT : *st.batLow + (lowT - *st.batLow) * (1 - std::exp(-dt / bl.tau));
        lowK = *st.batLow;
        const auto mixL = [&](double a, double b) { return a + (b - a) * lowK; };
        const auto swingArm = [&](Side s, double k, double mean, double el, double elK) {
            const double c = std::cos(2 * pi * (pR + (s == Side::Right ? 0.5 : 0)));
            const double pump = 1 + in.styleLevel * (s == Side::Left ? 0.24 : 0.10);
            j[sided(UpperarmR, s)].x += mean + k * P.armA * c * pump;
            rig::JointParams& fa = j[sided(ForearmR, s)];
            fa = {el + elK * k * P.elAmp * c, fa.y, fa.z};
        };
        const double kR = G.batArm * mixL(1, bl.swing);
        swingArm(Side::Right, kR, mixL(P.armMean, bl.armMean), mixL(P.el, bl.elbow), mixL(1, bl.elSwing));
        swingArm(Side::Left, detail::armShare(body_, tuning_, Side::Left, P.drive), P.armMean, P.el, 1);
        j[UpperarmR].y += bl.abd * lowK;
        j[ForearmR].z += bl.twist * lowK;
        // Carrying the bat running: the wrist flexes and deviates to the ulnar side so the barrel leans back,
        // and takes back most of the forearm's swing (a carry pose [D]).
        const double cR = std::cos(2 * pi * (pR + 0.5));
        j[HandR].x += mixL(20, bl.flex) * runK;
        j[HandR].y +=
            std::max(-30.0, std::min(18.0, -25 + 0.7 * kR * (P.armA + P.elAmp * mixL(1, bl.elSwing)) * cR)) *
            runK;
    }

    /// A stance leg's height at u: the measured angles contact -> mid-stance -> toe-off. Prototype: `legAt`.
    double legAt(double u) const {
        const double m = P.msA[2];
        std::array<double, 2> a{};
        for (std::size_t k = 0; k < 2; ++k) {
            a[k] = u < m ? P.ic[k] + (P.msA[k] - P.ic[k]) * smoothstep(u / m)
                         : P.msA[k] + (P.toA[k] - P.msA[k]) * smoothstep((u - m) / (1 - m));
        }
        return (T * std::cos(a[0] * d2r) + Lsh * std::cos(a[1] * d2r)) * S;
    }

    /// How much of a way downhill it is: by the fall from the planted foot to the next footprint, where that
    /// one slopes as well (a step down does not).
    void followDownhill(Vec2 planted, const std::optional<Vec2>& next) {
        const Tuning::Gait::Downhill& D = G.downhill;
        double share = 0;
        if (next && !in.air && (next->x - planted.x) * dir > S) {
            double sloped = 0;
            for (const GaitFoot& f : st.feet) {
                if (!f.stance && f.predicted) {
                    sloped = std::max(sloped, -f.predicted->slopeDeg);
                }
            }
            const double fall = std::atan2(next->y - planted.y, std::abs(next->x - planted.x)) / d2r;
            share = std::clamp((std::min(fall, sloped) - D.fromDeg) / (D.fullDeg - D.fromDeg), 0., 1.);
        }
        if (dt > 0) {
            detail::followCritically(st.downhill, st.downhillV, share, D.omega, dt);
        } else {
            st.downhill = share;
        }
    }

    /// The pelvis's height: walking, over the lower of the stance legs above their rolling feet; running, a
    /// spring-mass runner (contact, a dip to mid-stance, a rise to toe-off, a ballistic flight); on the
    /// support line between the feet, followed by springs. Sets the root and solves.
    void pelvisHeight() {
        const std::optional<Absorption>& bk = in.brake;
        // The support level: the line from the planted foot (the rear one when both are planted, the last
        // one in a flight) to the next footprint, at the body's position.
        const auto mid = [&](const GaitFoot& f) { return f.footprint.x + dir * 9 * S; };
        const GaitFoot& fR = st.feet[0];
        const GaitFoot& fL = st.feet[1];
        const int key = (fR.stance ? 1 : 0) | (fL.stance ? 2 : 0);
        Vec2 a{};
        std::optional<Vec2> b;
        if (fR.stance && fL.stance) {
            const bool rightFirst = (mid(fR) - mid(fL)) * dir < 0;
            const GaitFoot& f1 = rightFirst ? fR : fL;
            const GaitFoot& f2 = rightFirst ? fL : fR;
            a = {mid(f1), f1.footprint.y};
            b = Vec2{mid(f2), f2.footprint.y};
        } else {
            const GaitFoot* planted = fR.stance ? &fR : fL.stance ? &fL : nullptr;
            a = planted          ? Vec2{mid(*planted), planted->footprint.y}
                : st.lastSupport ? *st.lastSupport
                                 : Vec2{in.x, *st.groundY};
            const bool candR = !fR.stance && fR.predicted;
            const bool candL = !fL.stance && fL.predicted;
            const GaitFoot* nx = candR && candL ? (fL.swingU > fR.swingU ? &fL : &fR)
                                 : candR        ? &fR
                                 : candL        ? &fL
                                                : nullptr;
            if (nx) {
                b = Vec2{nx->predicted->x + dir * 9 * S, nx->predicted->y};
            }
        }
        if (key != 0) {
            st.lastSupport = a;
        }
        followDownhill(a, b);
        double gT = a.y;
        double vT = 0;
        if (b && (b->x - a.x) * dir > 1e-6) {
            const double t = (in.x - a.x) / (b->x - a.x);
            if (t >= 1) {
                gT = b->y;
            } else if (t > 0) {
                gT = a.y + (b->y - a.y) * t;
                vT = (b->y - a.y) / (b->x - a.x) * vx;
            }
        }
        if (!st.supportY || !(dt > 0)) {
            st.supportY = gT;
            st.supportV = vT;
        } else {
            detail::followCritically(*st.supportY, st.supportV, gT, G.levelOmega, dt, vT);
        }
        gMix = *st.supportY;
        const double gR = gMix + yShift;
        // Each leg's height above its own ground (the scheduled roll only: the extra heel rise follows the
        // pelvis, it must not lift it); uneven ground's difference to level feet followed by a spring.
        double hipW = infinity;
        double hipLevel = infinity;
        for (const Side s : sides) {
            const GaitFoot& f = st.feet[index(s)];
            if (!f.stance) {
                continue;
            }
            const double u = info[index(s)].u;
            hipW = std::min(hipW, legAt(u) + (f.footprint.y + yShift -
                                              stanceFoot(f.footprint, f.slopeDeg, u, 0).ankle.y));
            hipLevel = std::min(
                hipLevel, legAt(u) + (f.footprint.y + yShift - stanceFoot(f.footprint, 0, u, 0).ankle.y));
        }
        if (hipW == infinity) {
            hipW = hipLevel = st.lastHip ? *st.lastHip : legAt(0) + P.strikeRel[1] * S;
        } else {
            const double dH = hipW - hipLevel;
            if (!st.hipDiff || !(dt > 0)) {
                st.hipDiff = dH;
                st.hipDiffV = 0;
            } else {
                detail::followCritically(*st.hipDiff, st.hipDiffV, dH, G.levelOmega, dt);
            }
            hipW = hipLevel + *st.hipDiff;
        }
        // A stance leg lifting off leaves the pelvis to the other leg's height: the difference let go by a
        // spring [D].
        const auto legCount = [](int m) { return (m & 1) + ((m >> 1) & 1); };
        if (key != 0 && st.hipKey != 0 && legCount(st.hipKey) > legCount(key) && st.hipRaw && dt > 0) {
            st.hipOff = st.hipOff + std::min(0.0, *st.hipRaw + st.hipRawV * dt - hipW);
        }
        if (key != 0 && key == st.hipKey && st.hipRaw && dt > 0) {
            st.hipRawV = (hipW - *st.hipRaw) / dt;
        }
        st.hipRaw = key != 0 ? std::optional(hipW) : std::nullopt;
        st.hipKey = key;
        if (st.hipOff != 0 && dt > 0) {
            detail::followCritically(st.hipOff, st.hipOffV, 0, G.lowerOmega, dt);
        }
        if (std::abs(st.hipOff) < 1e-5) {
            st.hipOff = st.hipOffV = 0;
        }
        hipW += st.hipOff;
        double hipH = hipW;
        if (runK > 0) {
            const double tf = std::max(1e-3, (0.5 - duty) / P.fs);
            const double qs = std::fmod(2 * st.phase, 1);
            const double tm = P.toeMax;
            const std::array<double, 2> bT = rot2(-7.9, 2, -std::max(0.0, toeOff - tm) * d2r);
            const std::array<double, 2> aT = rot2(-12.4, 4.7, -toeOff * d2r);
            const double hIC = legAt(0) + P.strikeRel[1] * S;
            const double hMS = std::min(hIC, legAt(P.msA[2]) + ankleH);
            const double hTO = std::min(hIC, legAt(1) + (toeOff > tm ? bT[1] + aT[1] : 2 + aT[1]) * S);
            double hR = 0;
            if (qs < 2 * duty) {
                const double u = qs / (2 * duty);
                const double m = P.msA[2];
                hR = u < m ? hIC + (hMS - hIC) * smoothstep(u / m)
                           : hMS + (hTO - hMS) * smoothstep((u - m) / (1 - m));
            } else {
                const double tau = (qs - 2 * duty) / (1 - 2 * duty) * tf;
                const double v0 = (hIC - hTO) / tf + g * tf / 2;
                hR = hTO + v0 * tau - g * tau * tau / 2;
            }
            hipH = hipW + (hR - hipW) * runK;
        }
        // At double support a change of pace alters both contact angles at once.
        // Limit that transient before solving reach and planting the stance feet.
        if (in.changingPace && st.lastHip && dt > 0) {
            const double step = 105 * S * dt;
            hipH = std::clamp(hipH, *st.lastHip - step, *st.lastHip + step);
        }
        st.lastHip = hipH;
        hipH -= G.downhill.lowerCm * st.downhill * S;
        const double lat = (1.5 - runK) * S * (stanceR - stanceL);
        pose.joints = j;
        pose.yawDeg = in.yawDeg;
        pose.root = Vec3{tpl.root.x, gR - hipH + (bk ? bk->dropCm * S : 0), tpl.root.z} +
                    math::madd(right * lat, fwd, bk ? -bk->backCm * S : 0);
        rootY0 = pose.root.y;
        r1 = solve(body_, pose, fo);
    }

    double reachGap(Side s) const {
        const rig::Bone& sh = body_.bone(sided(ShankR, s));
        const double reach = (math::length(sh.at) + math::length(sh.to)) * S * 0.9985;
        return math::length(targets[index(s)] - r1.bones[sided(ThighR, s)].start) - reach;
    }

    /// A swing foot heading down to a lower footprint in the second half of its swing: its target is held
    /// in the world.
    double downW(Side s) const {
        const GaitFoot& f = st.feet[index(s)];
        return !f.stance && f.predicted && f.predictedY.value_or(0) > gMix
                   ? smoothstep((f.swingU - 0.5) / 0.5)
                   : 0;
    }

    void resolve() {
        r1 = solve(body_, pose, fo);
    }

    void lowerToReach() {
        const double lowest = rootY0 + detail::mostLowered * (T + Lsh) * S;
        for (int it = 0; it < 6; ++it) {
            double ex = 0;
            for (const Side s : sides) {
                if (st.feet[index(s)].stance) {
                    ex = std::max(ex, reachGap(s));
                } else if (downW(s) > 0) {
                    ex = std::max(ex, reachGap(s) * downW(s));
                }
            }
            if (ex <= 0 || pose.root.y >= lowest) {
                break;
            }
            pose.root = {pose.root.x, std::min(lowest, pose.root.y + ex * 1.05), pose.root.z};
            resolve();
            placeSwing();
        }
    }

    /// The swing ankles from their angles, relative to the hip; never below the ground (the lowest point
    /// of the foot at its real pitch). Prototype: `placeSwing`.
    void placeSwing() {
        for (const Side s : sides) {
            const std::size_t i = index(s);
            GaitFoot& f = st.feet[i];
            if (f.stance) {
                continue;
            }
            const SwingPlan& sw = info[i].plan;
            const Vec3 H = r1.bones[sided(ThighR, s)].start;
            // Fold the recovering leg, keeping both the take-off and landing tangents.
            const double drive = in.styleLevel * (1 - in.crouch) * math::bell(f.swingU) * (3 + 7 * runK);
            const double t1 = sw.ang[0] + drive;
            const double t2 = sw.ang[1] - 0.65 * drive;
            Vec3 ank = H + (fwd * ((T * std::sin(t1 * d2r) + Lsh * std::sin(t2 * d2r)) * S) +
                            up * (-(T * std::cos(t1 * d2r) + Lsh * std::cos(t2 * d2r)) * S));
            // Running: a clearance over the swing's second half, gone at the contact [D].
            {
                const double uu = f.swingU;
                const double c = uu < 0.5 ? 0 : std::sin(pi * (uu - 0.5) / 0.5);
                ank = math::madd(ank, up, G.run.clear * c * runK * S);
            }
            const double u = f.swingU;
            // Uneven ground: the swing ends on the predicted footprint, moved by its shift and by its height
            // against the support level, from 30 % of the swing [D]; heading down, the target does not follow
            // a pelvis lowered to reach it.
            if (sw.offDx && f.predicted) {
                const double d = f.predictedY.value_or(0) - gMix;
                const double w = smoothstep((u - 0.3) / 0.7);
                ank = {ank.x + *sw.offDx, ank.y + d * w - (d > 0 ? (pose.root.y - rootY0) * w : 0), ank.z};
            }
            // A start from standing: the swing starts where the foot is drawn, the difference from the
            // angles' path gone by half the swing.
            if (f.liftWorld) {
                const double u0 = f.swingU0;
                const double lw = 1 - smoothstep((u - u0) / std::max(0.05, 0.5 * (1 - u0)));
                if (!f.liftOffset) {
                    f.liftOffset = Vec2{f.liftWorld->x - ank.x, f.liftWorld->y - ank.y};
                }
                ank = {ank.x + f.liftOffset->x * lw, ank.y + f.liftOffset->y * lw, ank.z};
            }
            const double rel = u < 0.5 ? -P.swingPlantar * (1 - smoothstep(u / 0.5)) : 0;
            const double kb = smoothstep((u - 0.75) / 0.25);
            const Clearance cl = clearSwing(s, ank.x, ank.y, t2, rel, kb, sw.pitch, 0);
            f.relDeg = cl.rel;
            ank = {ank.x, std::min(ank.y, cl.y),
                   ank.z + (math::dot(sw.zoff, right) - math::dot(H - pose.root, right)) * right.z};
            targets[i] = ank;
            f.ankle = ank;
        }
    }

    /// The heel's rise the ankle's dorsiflexion limit demands (the shank's forward inclination over a flat
    /// foot).
    void heelRise() {
        for (const Side s : sides) {
            const std::size_t i = index(s);
            GaitFoot& f = st.feet[i];
            if (!f.stance) {
                continue;
            }
            const rig::LimbRotations ik =
                rig::twoBone(body_.skeleton(), r1, sided(ThighR, s), sided(ShankR, s), targets[i], fwd, 1);
            const Vec3 kv = ik.middle - ik.end;
            const double need = std::atan2(math::dot(kv, fwd), math::dot(kv, up)) / d2r -
                                std::min(P.dfMax, body_.bone(sided(FootR, s)).dof->a.maxDeg - 1) + f.slopeDeg;
            if (need > f.extraDeg) {
                f.extraDeg = std::min(need, 70.0);
                applyStance(s, stanceOf(s, f.extraDeg));
            }
        }
    }

    /// Push-off: a stance foot that cannot be reached late in the stance turns further about its toe tip
    /// (up to 70 deg); if even that does not reach, its swing starts now.
    void pushOff() {
        for (const Side s : sides) {
            const std::size_t i = index(s);
            GaitFoot& f = st.feet[i];
            if (!f.stance || info[i].u < 0.4) {
                continue;
            }
            const double u = info[i].u;
            const double wP = smoothstep((u - 0.4) / 0.1);
            const rig::Bone& sh = body_.bone(sided(ShankR, s));
            const double reach = (math::length(sh.at) + math::length(sh.to)) * S * 0.9985;
            const Vec3 H = r1.bones[sided(ThighR, s)].start;
            // Out of reach also when the hip would extend past its limit or the ankle dorsiflex past its.
            const rig::Bone& thigh = body_.bone(sided(ThighR, s));
            const double extMax = -thigh.dof->a.minDeg;
            const double dfLim = body_.bone(sided(FootR, s)).dof->a.maxDeg;
            const auto gap = [&](double th) {
                const StanceFoot res = stanceFoot(f.footprint, f.slopeDeg, u, th);
                const rig::LimbRotations ik =
                    rig::twoBone(body_.skeleton(), r1, sided(ThighR, s), sided(ShankR, s), res.ankle, fwd, 1);
                const Vec3 kv = ik.middle - ik.end;
                const double ext = -rig::quatToParams(thigh, ik.upper).x;
                const double dorsi = std::atan2(math::dot(kv, fwd), math::dot(kv, up)) / d2r + res.pitch;
                return std::max(
                    {math::length(res.ankle - H) - reach, (ext - extMax) * S, (dorsi - dfLim) * S});
            };
            if (gap(f.extraDeg) <= 0) {
                continue;
            }
            const double e0 = f.extraDeg;
            double lo = e0;
            double hi = 70;
            const bool beyond = gap(hi) > 0;
            if (beyond && wP < 1) { // coming in: up toward the most it can turn
                f.extraDeg = e0 + (hi - e0) * wP;
                applyStance(s, stanceOf(s, f.extraDeg));
                continue;
            }
            if (beyond) { // out of reach: an early toe-off
                f.stance = false;
                f.liftPhase = *f.phase;
                f.swingU = 0;
                f.swingU0 = 0;
                const std::array<double, 2> ang =
                    f.liftAngles ? *f.liftAngles : std::array<double, 2>{P.toA[0], P.toA[1]};
                info[i] = {true, 0,
                           SwingPlan{-toeOff, ang, right * (sideSign(s) * P.stepWidth * S), std::nullopt}};
                pitch[i] = -toeOff;
                f.pivot = FootPivot::None;
                f.toeDeg = 0;
                continue;
            }
            for (int k = 0; k < 20; ++k) {
                const double m = (lo + hi) / 2;
                if (gap(m) > 0) {
                    lo = m;
                } else {
                    hi = m;
                }
            }
            f.extraDeg = e0 + (hi - e0) * wP;
            applyStance(s, stanceOf(s, f.extraDeg));
        }
    }

    /// A foot that lands out of the leg's reach lands where the leg reached: its footprint moves back
    /// toward the hip, at most 12 cm a step, without a search [D]; a pelvis lowered by a swing reaching down
    /// stays that much lowered at the contact.
    void landedReach() {
        const bool anyLanded = st.feet[0].landed || st.feet[1].landed;
        if (anyLanded && st.lowered > 0) {
            double need = 0;
            for (const Side s : sides) {
                if (st.feet[index(s)].landed) {
                    need = std::max(need, reachGap(s));
                }
            }
            const double pre = std::min(need * 1.05, st.lowered + 0.1 * S);
            if (pre > 0) {
                pose.root = {pose.root.x, pose.root.y + pre, pose.root.z};
                resolve();
                placeSwing();
            }
        }
        for (const Side s : sides) {
            GaitFoot& f = foot(s);
            if (!f.landed) {
                continue;
            }
            for (int it = 0; it < 8; ++it) {
                const double gp = reachGap(s);
                if (gp <= 0) {
                    break;
                }
                const double hx = f.footprint.x - dir * std::min(gp * 1.15 + 0.02 * S, 12 * S);
                setPrint(s, holdFixed(hx));
                applyStance(s, stanceOf(s, f.extraDeg));
            }
        }
    }

    /// Swing feet after the IK: the ankle raised while a sole point would be below the ground, the foot
    /// keeping its pitch (the ankle within its range, turning at most `swingRelRate` deg/s).
    void swingClearance() {
        for (const Side s : sides) {
            const std::size_t i = index(s);
            GaitFoot& f = st.feet[i];
            if (f.stance) {
                continue;
            }
            const rig::Dof& footDof = *body_.bone(sided(FootR, s)).dof;
            std::optional<double> sh0;
            std::optional<double> shEnd;
            for (int it = 0; it < 10; ++it) {
                const rig::LimbRotations ik = rig::twoBone(body_.skeleton(), r1, sided(ThighR, s),
                                                           sided(ShankR, s), targets[i], fwd, 1);
                const Vec3 sv = ik.end - ik.middle;
                const double shankA = std::atan2(math::dot(sv, fwd), -math::dot(sv, up)) / d2r;
                const double u = f.swingU;
                if (!sh0) {
                    sh0 = shankA;
                }
                // Toes up for an uphill landing only as far as the ankle dorsiflexes from this shank.
                pitch[i] = std::min(pitch[i], footDof.a.maxDeg - 2 + shankA);
                // From the ankle angle the stance ended with, over the swing's first liftBlend.
                const double rel0 = u < 0.5 ? -P.swingPlantar * (1 - smoothstep(u / 0.5)) : 0;
                const double kb = smoothstep((u - 0.75) / 0.25);
                const double rel = f.relLiftDeg
                                       ? *f.relLiftDeg + (rel0 - *f.relLiftDeg) * smoothstep(u / G.liftBlend)
                                       : rel0;
                const double toeA = f.toeLiftDeg * (1 - smoothstep(u / G.liftBlend));
                Clearance cl = clearSwing(s, ik.end.x, ik.end.y, *sh0, rel, kb, pitch[i], toeA);
                if (f.relHeldDeg && dt > 0 && std::abs(cl.rel - *f.relHeldDeg) > G.swingRelRate * dt) {
                    const double rW = *f.relHeldDeg;
                    const double sign = cl.rel - rW > 0 ? 1 : cl.rel - rW < 0 ? -1 : 0;
                    cl = clearSwing(s, ik.end.x, ik.end.y, *sh0, rel, kb, pitch[i], toeA,
                                    rW + sign * G.swingRelRate * dt);
                }
                f.relDeg = cl.rel;
                if (ik.end.y <= cl.y + 1e-4) {
                    shEnd = shankA;
                    break;
                }
                targets[i] = {ik.end.x, cl.y, targets[i].z};
                f.ankle = targets[i];
            }
            if (shEnd && std::abs(*shEnd - *sh0) > 1e-6) {
                f.relDeg =
                    std::max(footDof.a.minDeg + 2, std::min(footDof.a.maxDeg - 2, *f.relDeg + *sh0 - *shEnd));
            }
            f.relHeldDeg = f.relDeg;
        }
    }

    void legs() {
        placeSwing();
        heelRise();
        pushOff();
        landedReach();
        // Early in a stance the pelvis lowers until the leg reaches its foot.
        lowerToReach();
        // Lowered to reach a foot, the pelvis follows the reach at once; let go, it rises with a spring [D].
        {
            const double low = pose.root.y - rootY0;
            if (!st.lowerF || !(dt > 0)) {
                st.lowerF = low;
                st.lowerV = 0;
            } else {
                const double from = *st.lowerF;
                double x = from;
                double vv = st.lowerV;
                detail::followCritically(x, vv, low, G.lowerOmega, dt);
                if (x <= low) {
                    vv = (low - from) / dt;
                    x = low;
                }
                st.lowerF = x;
                st.lowerV = vv;
            }
            if (*st.lowerF > low + 1e-6) {
                pose.root = {pose.root.x, rootY0 + *st.lowerF, pose.root.z};
                resolve();
                placeSwing();
            }
        }
        st.lowered = pose.root.y - rootY0;
        if (math::length(pose.root - Vec3{pose.root.x, rootY0, pose.root.z}) > 1e-6) {
            heelRise();
        }
        placeSwing();
        swingClearance();
    }

    /// The legs' rotations by IK; the planted feet at their pitch in the world, the swing feet following
    /// the shank (plantarflexed after toe-off, neutral by mid-swing, Novacheck 1998), turning to the strike
    /// pitch before contact; the toes.
    void footRotations() {
        for (const Side s : sides) {
            const std::size_t i = index(s);
            GaitFoot& f = st.feet[i];
            const rig::LimbRotations ik =
                rig::twoBone(body_.skeleton(), r1, sided(ThighR, s), sided(ShankR, s), targets[i], fwd, 1);
            pose.setRotation(sided(ThighR, s), ik.upper);
            pose.setRotation(sided(ShankR, s), ik.lower);
            if (f.stance) {
                const Vec3 H = r1.bones[sided(ThighR, s)].start;
                const Vec3 kv = ik.middle - H;
                const Vec3 sv = ik.end - ik.middle;
                f.liftAngles =
                    std::array<double, 2>{std::atan2(math::dot(kv, fwd), -math::dot(kv, up)) / d2r,
                                          std::atan2(math::dot(sv, fwd), -math::dot(sv, up)) / d2r};
            }
            const Quat Rsh = r1.bones[Pelvis].rotation * ik.upper * ik.lower;
            const Quat Rf = Rw * (math::rotY(-sideSign(s) * P.toeOut * d2r) * math::rotZ(pitch[i] * d2r));
            Quat qFoot;
            if (f.stance) {
                qFoot = math::conjugate(Rsh) * Rf;
            } else {
                const double u = f.swingU;
                const double rel = u < 0.5 ? -P.swingPlantar * (1 - smoothstep(u / 0.5)) : 0;
                qFoot = math::slerp(math::rotZ((f.relDeg ? *f.relDeg : rel) * d2r), math::conjugate(Rsh) * Rf,
                                    smoothstep((u - 0.75) / 0.25));
            }
            pose.setRotation(sided(FootR, s), qFoot);
            // The toes bent at the toe-off straighten over the same blend.
            if (f.stance) {
                f.relLiftDeg = f.relHeldDeg = rig::quatToParams(body_.bone(sided(FootR, s)), qFoot).x;
                f.toeLiftDeg = f.toeDeg;
            }
            const double toeA = f.stance ? f.toeDeg : f.toeLiftDeg * (1 - smoothstep(f.swingU / G.liftBlend));
            pose.setRotation(sided(ToesR, s), toeA > 0 ? math::rotZ(toeA * d2r) : Quat{});
        }
        st.params = {v, running, runK, P.fs, P.L, duty, P.sf, lean, P.kAng, P.ahead, P.Lu};
    }

    /// The bat's grip: from where it is (`gripK`, kept by the caller across generators) toward the low
    /// carry's share at `gripStep`'s rate, aimed when `batLow.aim` is set; kept off the head.
    void grip() {
        const int bat = body_.attachment("bat");
        const double gTo = G.batLow.aim ? lowK : 0;
        double gk = gTo;
        if (in.gripK) {
            gk = gripStep(*in.gripK, gTo, dt);
        }
        // (a body without the bat: no grip to turn and nothing to keep off the head; the prototype assumes
        // the bat)
        if (gk > 0.001 && G.batLow.aim && bat >= 0) {
            const auto groundAt = [&](double xx) -> std::optional<double> {
                const std::optional<double> gy = in.ground ? (*in.ground)(xx, in.y) : std::optional(in.y);
                return !gy || !std::isfinite(*gy) ? in.y : *gy;
            };
            batAim(
                body_, tuning_, pose, fo, st.batAim,
                BatAimInput{
                    .dtSeconds = dt, .k = gk, .dir = dir, .projection = in.projection, .groundAt = groundAt});
        } else {
            st.batAim.aim.reset();
            st.batAim.smoothed.reset();
            pose.gripK = gk > 0.001 ? gk : 0;
            if (gk > 0.001 && bat >= 0) {
                pose.attachmentDirection[static_cast<std::size_t>(bat)] = batGrip(body_, tuning_, gk);
            }
        }
        if (bat >= 0 && body_.heldIndex(Side::Right) == bat) {
            batClear(body_, tuning_, pose, fo);
        }
    }
};

} // namespace

Pose gait(const Body& body, const Tuning& tuning, GaitState& state, const GaitInput& input) {
    GaitFrame frame(body, tuning, state, input);
    return frame.run();
}

Pose gaitStart(const Body& body, const Tuning& tuning, GaitState& st, const GaitInput& in,
               const std::array<Vec3, 2>& ankles, const std::optional<GaitLanding>& landing) {
    const double S = body.unitsPerCm();
    const double dir = std::cos(in.yawDeg * pi / 180) >= 0 ? 1 : -1;
    // A start from standing: the pose drawn last, the feet down - the foot behind lifts off from where it
    // stands [D].
    const Pose* stand = landing && landing->stand ? &landing->pose : nullptr;
    std::optional<GaitLanding> land = stand ? std::nullopt : landing;
    st = GaitState{};
    GaitInput first = in;
    first.dtSeconds = 0;
    gait(body, tuning, st, first); // a first call sets up the setup and the feet
    const SolveOptions fo{.cheat = in.cheat};
    // The foot standing in the last pose (off a climb): the stance goes on from it, at the point of the
    // stance its ankle's place to the hip gives.
    if (land && land->planted) {
        const Side s0 = *land->planted;
        const Solved ra0 = solve(body, land->pose, fo);
        const GaitParams& pp = st.params;
        const double rel = (ankles[index(s0)].x - ra0.bones[sided(ThighR, s0)].start.x) * dir;
        land->foot = s0;
        land->at =
            std::max(0.02, std::min(0.9, (pp.aheadUnits - rel) / std::max(1e-6, pp.duty * pp.strideUnits)));
    }
    // The cycle's phase handed over: the feet in the air by `swing`, the others standing.
    if (land && land->phase) {
        land->foot.reset();
        land->at.reset();
    }
    const double duty = st.params.duty;
    const Side behind = land && land->foot                      ? other(*land->foot)
                        : (ankles[0].x - ankles[1].x) * dir < 0 ? Side::Right
                                                                : Side::Left;
    const Side ahead = other(behind);
    const auto pOf = [](double ph, Side s) { return std::fmod(ph + (s == Side::Right ? 0 : 0.5), 1); };
    st.phase = land && land->phase     ? *land->phase - std::floor(*land->phase)
               : land                  ? pOf(land->at ? *land->at * duty : 0.03, ahead)
               : behind == Side::Right ? std::fmod(duty + 0.02, 1)
                                       : std::fmod(duty + 0.02 + 0.5, 1);
    const std::optional<Solved> ra =
        !land ? std::nullopt : std::optional(land->drawn ? *land->drawn : solve(body, land->pose, fo));
    const auto angles = [](const Solved& r, Side s) {
        const Vec3 fwd = math::rotate(r.worldRotation, {1, 0, 0});
        const Vec3 up = math::rotate(r.worldRotation, {0, 1, 0});
        const auto ang = [&](Vec3 p0, Vec3 p1) {
            const Vec3 v = p1 - p0;
            return std::atan2(math::dot(v, fwd), -math::dot(v, up)) / d2r;
        };
        const Vec3 H = r.bones[sided(ThighR, s)].start;
        const Vec3 K = r.bones[sided(ShankR, s)].start;
        const Vec3 E = r.bones[sided(ShankR, s)].end;
        return std::array<double, 2>{ang(H, K), ang(K, E)};
    };
    for (const Side s : sides) {
        const std::size_t i = index(s);
        GaitFoot& f = st.feet[i];
        const Vec3 a = ankles[i];
        f.extraDeg = 0;
        f.phase = pOf(st.phase, s);
        if (land && (land->phase ? land->swing[i].has_value() : s != ahead)) {
            // The swing goes on from the leg's angles in the air (thigh and shank from the vertical, in the
            // facing frame), from swingU of it.
            f.stance = false;
            f.liftPhase = *f.phase;
            f.swingU0 = f.swingU = land->phase ? *land->swing[i] : land->swingU;
            f.liftAngles = angles(*ra, s);
            continue;
        }
        f.stance = true;
        // The heel below that ankle, on the ground there.
        const auto probe = [&](double x) -> std::optional<double> {
            const std::optional<double> gy = in.ground ? (*in.ground)(x, in.y) : std::optional(in.y);
            return !gy || !std::isfinite(*gy) ? std::nullopt : gy;
        };
        const Foothold fh =
            footholdAt(tuning.gait.foothold, S, dir, probe, a.x - dir * 6 * S, true, in.y, std::nullopt);
        f.footprint = {fh.x, fh.y, a.z};
        f.slopeDeg = fh.slopeDeg;
    }
    if (stand) {
        // The leg's angles from the vertical, the ankle's and the toes' as drawn: the swing's start.
        const Solved rs = solve(body, *stand, fo);
        GaitFoot& f = st.feet[index(behind)];
        f.liftAngles = angles(rs, behind);
        f.liftWorld = ankles[index(behind)];
        f.liftOffset.reset();
        f.relLiftDeg = f.relHeldDeg =
            rig::quatToParams(body.bone(sided(FootR, behind)),
                              math::conjugate(rs.bones[sided(ShankR, behind)].rotation) *
                                  rs.bones[sided(FootR, behind)].rotation)
                .x;
        f.toeLiftDeg =
            std::max(0.0, rig::quatToParams(body.bone(sided(ToesR, behind)),
                                            math::conjugate(rs.bones[sided(FootR, behind)].rotation) *
                                                rs.bones[sided(ToesR, behind)].rotation)
                              .x);
    }
    // The support level starts on these feet.
    st.supportY.reset();
    st.lowerF.reset();
    st.hipKey = 0;
    st.hipRaw.reset();
    st.hipOff = st.hipOffV = 0;
    st.x = in.x;
    // The pelvis starts from the drawn pose's angles.
    const Pose* p0 = !land ? stand : land->drawn ? nullptr : &land->pose;
    st.pelvisFrom = p0 ? std::optional(p0->hasRotation(Pelvis)
                                           ? rig::quatToParams(body.bone(Pelvis), p0->rotations[Pelvis])
                                           : p0->joints[Pelvis])
                       : std::nullopt;
    st.pelvisSeconds = 0;
    // The first frame's pose on the standing feet.
    return gait(body, tuning, st, first);
}

} // namespace prkos::biped
