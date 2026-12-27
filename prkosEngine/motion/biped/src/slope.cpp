#include "prkos/motion/biped/slope.hpp"

#include "follow.hpp"
#include "gaitSetup.hpp"
#include "prkos/motion/biped/bat.hpp"
#include "slopeInternal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace prkos::biped {

using math::Quat;
using math::smoothstep;
using math::Vec3;

namespace detail {

namespace {
constexpr double d2r = degToRad;
constexpr double twoPi = 2 * std::numbers::pi;
} // namespace

SlopeFrame::SlopeFrame(const Body& body, const Tuning& tuning, SlopeState& state, const SlopeInput& input)
    : body_(body), tuning_(tuning), C(tuning.slope), st(state), in(input), S(body.unitsPerCm()),
      dt(input.dtSeconds > 0 || input.dtSeconds < 0 ? input.dtSeconds : 0), x(input.x), y(input.y),
      yaw(input.yawDeg), side(input.side != 0 ? input.side : 1) {
    fo.cheat = input.cheat;
    base = input.base ? *input.base : namedPose("stand");
    st.seconds = st.seconds + dt;
}

// ----------------------------------------------------------------------------------------------------
// surface

// One query per world unit per frame, sampled every 1/8 unit (a hand moving along a 65 deg slope stepped 1 cm
// every third frame at 1/10 speed when it was rounded to the nearest sample): `k` is the sample's index.
std::optional<double> SlopeFrame::surfaceSample(double k) {
    const auto it = cache.find(k);
    if (it != cache.end()) {
        return it->second;
    }
    // (in her box she reaches farther up the slope than the ground is looked for from the box's height)
    const double near = in.inBox ? y - side * (k / 8 - x) * std::tan(std::min(aP, 70.0) * d2r) : y;
    std::optional<double> g = in.surface ? (*in.surface)(k / 8, near) : std::nullopt;
    if (g && !std::isfinite(*g)) {
        g.reset();
    }
    cache.emplace(k, g);
    return g;
}

// The true surface at xx, linear between the samples.
std::optional<double> SlopeFrame::surfaceAt(double xx) {
    const double u = xx * 8;
    const double k0 = std::floor(u);
    const double f = u - k0;
    const std::optional<double> a = surfaceSample(k0);
    if (f < 1e-9) {
        return a;
    }
    const std::optional<double> b = surfaceSample(k0 + 1);
    if (!a) {
        return f >= 0.5 ? b : std::nullopt;
    }
    if (!b) {
        return f < 0.5 ? a : std::nullopt;
    }
    return *a + (*b - *a) * f;
}

// The surface smoothed for the body: a Gaussian over 3 sigma each way, a unit apart.
double SlopeFrame::smoothed(double xx) {
    const double sig = C.sigma;
    double a = 0;
    double w = 0;
    if (in.inBox) {
        // (past an edge the ground goes on level: averaged over what there is alone, it would fall toward the
        // edge, and she would crouch down on a slope's top)
        for (const int way : {-1, 1}) {
            std::optional<double> last = surfaceAt(xx);
            for (double i = way > 0 ? std::floor(xx) + 1 : std::floor(xx); std::abs(i - xx) <= 3 * sig;
                 i += way) {
                const std::optional<double> g = surfaceAt(i);
                last = g ? g : last;
                if (last) {
                    const double k = std::exp(-0.5 * std::pow((i - xx) / sig, 2));
                    a += k * *last;
                    w += k;
                }
            }
        }
        return w > 0 ? a / w : y;
    }
    for (double i = std::ceil(xx - 3 * sig), i1 = std::floor(xx + 3 * sig); i <= i1; i++) {
        const std::optional<double> g = surfaceAt(i);
        if (!g) {
            continue;
        }
        const double k = std::exp(-0.5 * std::pow((i - xx) / sig, 2));
        a += k * *g;
        w += k;
    }
    return w > 0 ? a / w : y;
}

double SlopeFrame::angleAt(double xx) {
    return std::max(-20.0,
                    std::min(80.0, std::atan2(-(smoothed(xx + 1) - smoothed(xx - 1)) * side, 2) / d2r));
}

SlopeFrame::Frame SlopeFrame::frameOf(double angleDeg) const {
    return {{side * std::cos(angleDeg * d2r), -std::sin(angleDeg * d2r), 0},
            {-side * std::sin(angleDeg * d2r), -std::cos(angleDeg * d2r), 0}};
}

double SlopeFrame::aheadOf(double from, double span) const {
    return in.cycle ? in.cycle->ahead(from, span) : span;
}

// ----------------------------------------------------------------------------------------------- the rhythm

// Speed and phase, from the distance along the smoothed surface (cm) and the physics' climb rhythm.
void SlopeFrame::rhythm() {
    const double ds = st.lastOnSurface ? math::length(B - *st.lastOnSurface) / S *
                                             (math::dot(B - *st.lastOnSurface, tU) >= 0 ? 1 : -1)
                                       : 0;
    st.lastOnSurface = B;
    const double vNow = dt > 0 ? std::abs(ds) / 100 / dt : 0;
    st.speedMs = !st.speedMs ? vNow : *st.speedMs + (vNow - *st.speedMs) * (1 - std::exp(-dt / 0.08));
    const std::optional<SlopeCycle>& cyc = in.cycle;
    v = cyc ? cyc->speedMs : *st.speedMs;
    mv = smoothstep(v / 0.4);
    haste = smoothstep((v - C.haste[0]) / (C.haste[1] - C.haste[0]));
    Lc = cyc ? cyc->lengthCm : lerpTable(C.cycle, v);
    duty = cyc ? cyc->duty : std::min(lerpTable(C.duty, v), C.stanceMax / Lc);
    kA = smoothstep((aP - C.walkA[0]) / (C.walkA[1] - C.walkA[0]));
    st.climbShare = kA;
    st.groundAngleDeg = aP;
    // (a stance covers at most stanceMax cm: the legs' room on the slope - the walk's covers its own)
    if (cyc && aheadOf(0, duty) * Lc > C.stanceMax) {
        duty += (cyc->phaseAt(C.stanceMax / Lc) - duty) * kA;
    }
    Dst = aheadOf(0, duty) * Lc;
    st.phase = cyc ? cyc->phase : std::fmod(st.phase + std::abs(ds) / Lc, 1.0);
    phi = st.phase;
}

// ------------------------------------------------------------------------------------------------ the trunk

// The trunk's lean, the whole body's rhythm (C.body) and the arms' swing: joint parameters added to `base`.
void SlopeFrame::trunk() {
    const auto add = [&](Bone id, int component, double a) {
        pose.joints[id][static_cast<std::size_t>(component)] += a;
    };
    const double lean = lerpTable(C.trunk, aP);
    add(Pelvis, 0, 0.45 * lean);
    add(Spine1, 0, 0.2 * lean);
    add(Spine2, 0, 0.2 * lean);
    add(Spine3, 0, 0.15 * lean);
    add(Neck, 0, -0.55 * lean);
    add(Head, 0, -0.2 * lean);
    // THE WHOLE BODY (C.body): per segment up the chain `lag` later - the push (the rhythm's, else a step's
    // cosine), the weight over the right foot (+1 in its mid-stance, -1 in the left's), the pelvis's turn (+:
    // the right hip forward, most at the right foot's touchdown), the bat hand's reach (its swing's bell,
    // last frame's)
    const Tuning::Slope::WholeBody& Bd = C.body;
    const auto push = [&](double q) {
        return in.cycle && in.cycle->push ? (*in.cycle->push)(q) : std::cos(twoPi * (2 * q - 0.45));
    };
    const auto wR = [&](double q) { return std::cos(twoPi * (q - duty / 2)); };
    const auto turn = [&](double q) { return std::cos(twoPi * q); };
    const double stabShareBefore = st.stabShare.value_or(0);
    const double reachK = st.knob && !st.knob->stance ? math::bell(st.knob->u) * stabShareBefore : 0;
    // (and the empty left hand's: the other way - the two hands' reaches alternate, as a crawl's)
    const double reachL = st.palm && !st.palm->stance ? math::bell(st.palm->u) * stabShareBefore : 0;
    struct Segment {
        Bone id;
        double kS;
        double kL;
        double kT;
        int n;
    };
    const std::array<Segment, 4> segs{{{Pelvis, 0.2, 1, 1, 0},
                                       {Spine1, 0.35, 0.4, 0, 1},
                                       {Spine2, 0.3, 0.35, -0.5, 2},
                                       {Spine3, 0.15, 0.25, -0.5, 3}}};
    sagSum = 0;
    latSum = 0;
    twSum = 0;
    for (const Segment& sg : segs) {
        const double q = phi - sg.n * Bd.lag;
        // Emphasise the push above the hips. The leg room fed back to the body's
        // climb rhythm must not change when the visual style changes.
        const double drive = sg.id == Pelvis ? 1 : 1 + 0.6 * in.styleLevel * kA;
        const double sag =
            -Bd.sag * mv * sg.kS * push(q) * drive * (in.inBox ? 1 - C.inBox.steady * haste : 1);
        add(sg.id, 0, sag);
        sagSum += sag;
        if (sg.id == Pelvis) {
            add(sg.id, 1, -Bd.obl * mv * wR(q));
            add(sg.id, 2, Bd.yaw * mv * turn(q));
            continue;
        }
        const double lt = Bd.lat * mv * sg.kL * wR(q);
        add(sg.id, 1, lt);
        latSum += lt;
        const double tw =
            sg.kT * Bd.chest * mv * turn(q) + (sg.n >= 2 ? 0.5 * Bd.reach * (reachK - reachL) : 0);
        add(sg.id, 2, tw);
        twSum += tw;
    }
    // (the right shoulder up and forward with the reach - the left with the palm's; the eyes up the slope:
    // the neck and the head take the trunk's pump, side bend and twist back)
    add(ClavicleR, 0, Bd.clav[0] * reachK);
    add(ClavicleR, 1, Bd.clav[1] * reachK);
    add(ClavicleL, 0, Bd.clav[0] * reachL);
    add(ClavicleL, 1, Bd.clav[1] * reachL);
    // (and into the slope with the stab, Bd.stab deg x kStab (last frame's): the spine only - the pelvis's
    // tilt is the legs' room)
    {
        const double kS = Bd.stab * std::max(0.0, std::min(1.0, stabShareBefore));
        add(Spine1, 0, 0.35 * kS);
        add(Spine2, 0, 0.35 * kS);
        add(Spine3, 0, 0.3 * kS);
        add(Neck, 0, -0.5 * kS);
        add(Head, 0, -0.2 * kS);
    }
    add(Neck, 0, -0.6 * Bd.gaze * sagSum);
    add(Head, 0, -0.4 * Bd.gaze * sagSum);
    add(Neck, 1, -Bd.gaze * latSum);
    add(Neck, 2, -0.6 * Bd.gaze * twSum);
    add(Head, 2, -0.4 * Bd.gaze * twSum);
    st.latDeg = latSum;
}

// How far the arms are a run's: not a steady climb's, nor on ground so steep that the hands help.
double SlopeFrame::runArms() const {
    if (in.inBox) {
        return haste;
    }
    return haste * (1 - smoothstep((aP - C.runArms[0]) / (C.runArms[1] - C.runArms[0])));
}

// How the arm of side `s` swings on level ground at `speed` m/s: a walk's, by haste into a run's with the
// elbow bent - the bat's arm lower (Tuning::Gait::BatLow), as in the gait.
SlopeFrame::ArmSwing SlopeFrame::levelArm(Side s, double speed) const {
    const double k = armShare(body_, tuning_, s, 0);
    const GaitCycle W = gaitCycle(body_, tuning_, speed);
    const ArmSwing walk{W.armMeanDeg, k * W.armAmpDeg, W.elbowDeg, k * W.elbowAmpDeg, 0};
    if (haste <= 0) {
        return walk;
    }
    const ModeSetup R = modeSetup(body_, tuning_, roundHalfUp(speed * 50) / 50, true, 0);
    ArmSwing run{R.armMean, k * R.armA, R.el, k * R.elAmp, 0};
    if (body_.held(s) != nullptr && body_.heldIndex(s) == body_.attachment("bat")) {
        const Tuning::Gait::BatLow& low = tuning_.gait.batLow;
        const double w = smoothstep((speed - low.v[0]) / (low.v[1] - low.v[0]));
        const auto mix = [w](double a, double b) { return a + (b - a) * w; };
        run = {mix(run.mean, low.armMean), run.amp * mix(1, low.swing), mix(run.elbow, low.elbow),
               run.elbowAmp * mix(1, low.swing * low.elSwing), low.abd * w};
    }
    const auto mix = [this](double a, double b) { return a + (b - a) * haste; };
    return {mix(walk.mean, run.mean), mix(walk.amp, run.amp), mix(walk.elbow, run.elbow),
            mix(walk.elbowAmp, run.elbowAmp), mix(walk.out, run.out)};
}

// The arms swing with the legs, forward toward the slope as it steepens; the walk's swing below them by kA.
void SlopeFrame::armsSwing() {
    const double am = lerpTable(C.arm, aP);
    const double aa = lerpTable(C.armA, aP) * mv * (1 + 0.3 * in.styleLevel);
    const double el = lerpTable(C.elbow, aP);
    for (const Side s : sides) {
        const double c = std::cos(twoPi * (phi + (s == Side::Right ? 0.5 : 0)));
        pose.joints[sided(UpperarmR, s)] = {am + aa * c, 12, 0};
        pose.joints[sided(ForearmR, s)] = {el + 8 * mv * c, 0, base[sided(ForearmR, s)].z};
    }
    // (the walk's below them - kA -: the gait's swing at the walk's speed, loaded as the hands are (armShare)
    // - the climb's elbow 90 deg stood the bat up at the chest within a step onto the slope; and a run's go
    // on through it: the arms drive the legs)
    const double own = kA * (1 - runArms());
    if (own < 1) {
        const double speed = in.cycle ? in.cycle->lengthCm * in.cycle->frequencyHz / 100 : v;
        for (const Side s : sides) {
            const double c = std::cos(twoPi * (phi + (s == Side::Right ? 0.5 : 0)));
            const ArmSwing swing = levelArm(s, speed);
            const rig::JointParams ua = base[sided(UpperarmR, s)];
            const rig::JointParams fa = base[sided(ForearmR, s)];
            const std::array<double, 3> wU{ua.x + swing.mean + swing.amp * c, ua.y + swing.out, ua.z};
            const std::array<double, 3> wF{swing.elbow + swing.elbowAmp * c, fa.y, fa.z};
            rig::JointParams& ju = pose.joints[sided(UpperarmR, s)];
            rig::JointParams& jf = pose.joints[sided(ForearmR, s)];
            const rig::JointParams cu = ju;
            const rig::JointParams cf = jf;
            for (std::size_t i = 0; i < 3; ++i) {
                ju[i] = wU[i] + (cu[i] - wU[i]) * own;
                jf[i] = wF[i] + (cf[i] - wF[i]) * own;
            }
        }
    }
    if (kE < 1) {
        for (std::size_t n = 0; n < tuning_.trunkIds.size(); ++n) {
            const Bone id = tuning_.trunkIds[n];
            const rig::JointParams a = st.from->joints[n];
            const rig::JointParams b = pose.joints[id];
            for (std::size_t i = 0; i < 3; ++i) {
                pose.joints[id][i] = a[i] + (b[i] - a[i]) * kE;
            }
        }
    }
}

// ----------------------------------------------------------------------------------------------- the pelvis

double SlopeFrame::softMax(double a, double b, double k) const {
    const double hh = std::max(0.0, k - std::abs(a - b)) / k;
    return std::max(a, b) + hh * hh * k / 4;
}

// How far her hips are off the smoothed surface on ground of this angle, x the standing hip height.
double SlopeFrame::hipShare(double angleDeg) const {
    if (!in.inBox) {
        return lerpTable(C.hip, angleDeg);
    }
    const double slow = lerpTable(C.inBox.hipSlow, angleDeg);
    return slow + (lerpTable(C.inBox.hipRun, angleDeg) - slow) * haste;
}

// Her hips for a box at xx on ground of this angle, and the place on the smoothed surface they are off: under
// the box's middle, or in her box as far up the slope as brings them over it.
SlopeFrame::Hips SlopeFrame::hipsOver(double xx, double angleDeg, const Frame& frame) {
    const double off = hipShare(angleDeg) * hip0 * S;
    double under = xx;
    if (in.inBox) {
        const double over = smoothstep((angleDeg - C.inBox.over[0]) / (C.inBox.over[1] - C.inBox.over[0]));
        under += side * over * off * std::sin(angleDeg * d2r);
    }
    Hips out{{under, smoothed(under), 0}, {}};
    out.at = math::madd(out.foot, frame.normal, off);
    // Where the ground up there is less steep she comes over the slope's top, and what is up there would be
    // too near: her hips go round the top as far off it as they are off the slope.
    const double top = in.inBox ? smoothstep((angleDeg - angleAt(under)) / C.inBox.top) : 0;
    if (top > 0) {
        double highest = out.at.y;
        for (double aside = -std::floor(off); aside <= off; aside += 1) {
            if (const std::optional<double> g = surfaceAt(out.at.x + aside)) {
                highest = std::min(highest, *g - std::sqrt(off * off - aside * aside));
            }
        }
        out.at.y += (highest - out.at.y) * top;
    }
    return out;
}

Vec3 SlopeFrame::rootAt(double liftCm) const {
    Vec3 p = math::madd(hips.at, nU, (bob + liftCm) * S);
    p.z = tplRootZ + shiftZ;
    return p;
}

// The pelvis's place: the slope's own, the last pose's carried in over the entry, and - on an axis where the
// last pose was ahead (up the slope's way) or higher than the slope's own place - the wait there.
void SlopeFrame::placeRoot() {
    const Vec3 T = pose.root;
    if (st.carry) {
        pose.root = math::madd(T, *st.carry, carryK);
        pose.root.z = tplRootZ + st.carry->z * carryK;
    }
    if (!st.wait || !(st.wait->along || st.wait->up)) {
        return;
    }
    SlopeWait& W = *st.wait;
    const double e = 1 - std::exp(-W.seconds / C.waitT);
    const double kx = C.waitK[0] * S;
    const double ky = C.waitK[1] * S;
    // (never ahead of the box: from a run it coasted on half a metre, ahead of the box and into the slope)
    const auto sn = [&](double a, double b, double k) { return -softMax(-a, -b, k); };
    // (the bob goes on through the wait: the wait is the trend's - its place and the slope's without their
    // bobs)
    const Vec3 bV = nU * (bob * S);
    const Vec3 b0 = W.bob;
    const Vec3 Tn = T - bV;
    const double Hx =
        side * sn(side * (W.from.x - b0.x + W.velocity.x * C.waitT * e), side * (x - bV.x), 3 * S);
    const double Hy = W.from.y - b0.y + W.velocity.y * C.waitT * e + W.drop;
    // (let go once the slope's place is past the band: the soft maximum is then the slope's place)
    if (W.along) {
        pose.root.x = side * softMax(side * Hx, side * Tn.x, kx) + bV.x;
        if ((Tn.x - Hx) * side > kx) {
            W.along = false;
        }
    }
    if (W.up) {
        pose.root.y = -softMax(-Hy, -Tn.y, ky) + bV.y;
        if (Hy - Tn.y > ky) {
            W.up = false;
        }
    }
    // (the soft maximum's own excess at the entry: carried away over the entry)
    if (!W.carried) {
        W.carried = std::array<double, 2>{W.from.x - pose.root.x, W.from.y - pose.root.y};
    }
    pose.root.x += (*W.carried)[0] * (1 - kE);
    pose.root.y += (*W.carried)[1] * (1 - kE);
}

// The pelvis on the smoothed surface: off it by hip(angle) (+ a rise once a step, + what the knees need),
// over the standing foot sideways; the entry's carry and wait; then the first solve.
void SlopeFrame::pelvisPlace() {
    Pose tpl;
    tpl.joints = base;
    tpl.yawDeg = yaw;
    tpl = grounded(body_, tpl, x, y, fo);
    templateSolved = solve(body_, tpl, fo);
    tplRootZ = tpl.root.z;
    Rw = templateSolved.worldRotation;
    hip0 = (y - tpl.root.y) / S;
    h = hipShare(aP) * hip0;
    hips = hipsOver(x, aP, {tU, nU});
    const Tuning::Slope::WholeBody& Bd = C.body;
    const auto wR = [&](double q) { return std::cos(twoPi * (q - duty / 2)); };
    bob = lerpTable(C.bob, v) * mv * (0.5 - (kA - 0.5) * std::cos(4 * std::numbers::pi * (phi - duty / 2)));
    // (and over the standing foot, sideways: the right is -z facing right)
    shiftZ = Bd.shift * mv * wR(phi) * (std::cos(yaw * d2r) >= 0 ? -1 : 1) * S;
    pose.root = rootAt(st.lift);
    // (the entry: the last pose's pelvis carried in over enterT - or, on an axis where it was ahead or higher
    // than the slope's own place, waiting there: C.waitT, C.waitK. A run does not wait: she is up the slope
    // before the slope's place comes)
    if (st.from && !st.entered) {
        const Vec3 P0 = Vec3{x, y, 0} + st.from->offset;
        st.carry = P0 - pose.root;
        st.entered = true;
        SlopeWait W;
        W.from = P0;
        W.bob = nU * (bob * S);
        W.velocity = st.from->velocity;
        W.along = haste < 0.5 && st.carry->x * side > 0;
        W.up = haste < 0.5 && st.carry->y < 0;
        W.seconds = 0;
        st.wait = W;
        if (W.along) {
            st.carry->x = 0;
        }
        if (W.up) {
            st.carry->y = 0;
        }
    }
    if (st.wait) {
        st.wait->seconds += dt;
    }
    carryK = st.carry ? 1 - kE : 0;
    placeRoot();
    r = solve(body_, pose, fo);
}

// ------------------------------------------------------------------------------------------------- the frame

SlopeResult SlopeFrame::run() {
    // THE SURFACE
    ang = in.angleDeg ? std::clamp(*in.angleDeg, -20.0, 80.0) : angleAt(x);
    aP = std::max(0.0, ang);
    const Frame fr = frameOf(ang);
    tU = fr.along;
    nU = fr.normal;
    B = {x, smoothed(x), 0};
    rhythm();
    kE = st.from ? smoothstep(st.seconds / (C.enterT * (1 - C.hasteEnter * haste))) : 1;
    // THE POSE OF THE TRUNK
    pose.joints = base;
    pose.yawDeg = yaw;
    trunk();
    armsSwing();
    // (the bat's grip, on from last frame's)
    gk = in.gripK && *in.gripK != 0 && !std::isnan(*in.gripK) ? gripStep(*in.gripK, 0, dt) : 0;
    pose.gripK = gk;
    const int bat = body_.attachment("bat");
    if (gk > 0 && bat >= 0) {
        pose.attachmentDirection[static_cast<std::size_t>(bat)] = batGrip(body_, tuning_, gk);
    }
    pelvisPlace();
    feetSetUp();
    footsteps();
    legsStage();
    armsStage();
    return finish();
}

} // namespace detail

void slopeStart(const Body& body, const Tuning& tuning, SlopeState& st, const SlopeStartInput& in) {
    using detail::degToRad;
    st = SlopeState{};
    st.speedMs = in.speedMs;
    if (!in.previous) {
        return;
    }
    const Pose& pp = in.previous->pose;
    SolveOptions fo;
    fo.cheat = in.cheat;
    const Solved r = solve(body, pp, fo);
    SlopeFrom from;
    if (in.gait && in.gait->vx) {
        from.approachMs = std::abs(*in.gait->vx) / (100 * body.unitsPerCm());
    }
    from.offset = {pp.root.x - in.previous->x, pp.root.y - in.previous->y, pp.root.z};
    // (the pelvis's speed, world: the trunk's wait starts from it)
    const std::optional<SlopeFrameBefore>& p2 = in.beforeThat;
    from.velocity = p2 && p2->dtSeconds > 0 ? Vec3{(pp.root.x - p2->pose.root.x) / p2->dtSeconds,
                                                   (pp.root.y - p2->pose.root.y) / p2->dtSeconds, 0}
                                            : Vec3{0, 0, 0};
    for (std::size_t n = 0; n < tuning.slopeIds.size(); ++n) {
        const Bone id = tuning.slopeIds[n];
        const rig::Bone& bone = body.bone(id);
        if (pp.hasRotation(id)) {
            from.rotation[n] = pp.rotations[static_cast<std::size_t>(id)];
            from.joints[n] = rig::quatToParams(bone, pp.rotations[static_cast<std::size_t>(id)]);
        } else {
            from.rotation[n] =
                rig::clampQuat(bone, rig::paramsToQuat(bone, pp.joints[static_cast<std::size_t>(id)]));
            from.joints[n] = pp.joints[static_cast<std::size_t>(id)];
        }
    }
    st.from = from;
    // the feet: where the last pose had the shoe tips, their pitch, their speed (from the frame before), and
    // the gait's phase and stances when it was the gait
    const double side = std::cos(pp.yawDeg * std::numbers::pi / 180) >= 0 ? 1 : -1;
    std::optional<Solved> r2;
    if (p2) {
        r2 = solve(body, p2->pose, fo);
    }
    st.phase = in.gait ? in.gait->phase : 0;
    std::array<SlopeFootBefore, 2> feet0{};
    for (const Side s : sides) {
        SlopeFootBefore& f = feet0[index(s)];
        f.tip = r.points[sided(TipR, s)];
        const Vec3 vf = math::rotate(r.bones[sided(FootR, s)].rotation, {1, 0, 0});
        f.pitch = std::atan2(-vf.y, vf.x * side) * 180 / std::numbers::pi;
        f.velocity = {0, 0, 0};
        if (r2 && p2->dtSeconds > 0) {
            f.velocity = (f.tip - r2->points[sided(TipR, s)]) * (1 / p2->dtSeconds);
        }
        f.stance = in.gait ? in.gait->feet[index(s)].stance : true;
        f.kneeDirection = math::normalized(r.bones[sided(ThighR, s)].end - r.bones[sided(ThighR, s)].start);
        const Bone toes = sided(ToesR, s);
        const rig::JointParams tq =
            pp.hasRotation(toes)
                ? rig::quatToParams(body.bone(toes), pp.rotations[static_cast<std::size_t>(toes)])
                : pp.joints[static_cast<std::size_t>(toes)];
        f.toeDeg = tq.x;
        f.ankle = r.bones[sided(ShankR, s)].end;
    }
    (void)degToRad;
    st.feetBefore = feet0;
}

SlopeResult slope(const Body& body, const Tuning& tuning, SlopeState& state, const SlopeInput& input) {
    detail::SlopeFrame frame(body, tuning, state, input);
    return frame.run();
}

} // namespace prkos::biped
