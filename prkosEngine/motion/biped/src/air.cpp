#include "prkos/motion/biped/air.hpp"

#include "common.hpp"
#include "landingPrediction.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/motion/biped/landing.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace prkos::biped {

using math::smoothstep;

namespace {

constexpr double pi = std::numbers::pi;

template <std::size_t N>
std::array<double, N> mix(const std::array<double, N>& a, const std::array<double, N>& b, double k) {
    std::array<double, N> o{};
    for (std::size_t i = 0; i < N; ++i) {
        o[i] = a[i] + (b[i] - a[i]) * k;
    }
    return o;
}

rig::JointParams mix(rig::JointParams a, rig::JointParams b, double k) {
    return {a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k};
}

/// The bones blended in and kept: the limbs, the trunk, the pelvis (`LIMB`, `TRUNK`, 'pelvis').
template <typename F> void forEachKeptBone(const Tuning& tuning, F&& f) {
    for (const Bone b : tuning.limb) {
        f(b);
    }
    for (const Bone b : tuning.trunk) {
        f(b);
    }
    f(Pelvis);
}

} // namespace

double spinOf(const Pose& pose) {
    return pose.spin + pose.wspin * (std::cos(pose.yawDeg * pi / 180) >= 0 ? 1 : -1);
}

void airStart(const Body& body, const Tuning& tuning, AirState& st, const AirStartInput& in) {
    st = AirState{};
    st.kind = in.kind;
    st.lead = in.lead;
    st.run = std::max(0.0, std::min(1.0, in.run));
    // The limbs, the trunk and the pelvis of the pose on the ground, blended into the air's schedule.
    const std::optional<Pose>& pp = in.prevPose;
    if (pp) {
        forEachKeptBone(tuning, [&](Bone b) {
            st.from[b] =
                pp->hasRotation(b) ? rig::quatToParams(body.bone(b), pp->rotations[b]) : pp->joints[b];
        });
    }
    st.prevRootRel =
        pp && in.prevY ? std::optional(pp->root.y - *in.prevY) : std::nullopt; // the pelvis over the box
    st.prevRootRelX = pp && in.prevX ? std::optional(pp->root.x - *in.prevX) : std::nullopt; // and along it
    // A jump out of a roll: its turn goes on to the nearer upright and its tilt back to 0, in 0.18 s.
    const double sp = pp ? std::fmod(spinOf(*pp), 2 * pi) : 0;
    if (std::abs(sp) > 1e-3 || (pp && pp->tilt != 0)) {
        const double sign = sp > 0 ? 1 : sp < 0 ? -1 : 0;
        st.spinCarry = AirSpinCarry{sp - (std::abs(sp) > pi ? sign * 2 * pi : 0), pp->tilt, 0};
    }
}

void airDouble(AirState& st, bool flip) {
    st.wantFlip = flip; // planned in the next air() call, on the new trajectory
    st.flip.reset();
    // A second take-off: a fresh extension and tuck from the pose it has now.
    st.kind = AirKind::Jump;
    if (st.carry) {
        st.carry->t0 -= st.tSeconds; // what is left of the first take-off's carry fades on from where it is
    }
    st.tSeconds = 0;
    st.from = st.current;
    st.lead.reset();
}

Pose air(const Body& body, const Tuning& tuning, AirState& st, const AirInput& in) {
    const Tuning::Air& A = tuning.air;
    const Tuning::Air::Legs& L = A.legs;
    const double unitsPerCm = body.unitsPerCm();
    const SolveOptions fo{.cheat = in.cheat};
    const std::array<rig::JointParams, rig::maxBones> base = in.base ? *in.base : namedPose("stand");
    const double dt = in.dtSeconds;
    st.tSeconds = st.tSeconds + dt;
    const double t = st.tSeconds;
    const std::optional<detail::PredictedLanding> land = detail::predictLanding(
        {in.x, in.y, in.vx, in.vy, in.g, in.maxFall, in.halfWidth, in.ground, in.vyPath});
    const double tl = land ? land->t : std::numeric_limits<double>::infinity();
    st.landing = land ? std::optional(AirLanding{land->t, land->x, land->y}) : std::nullopt;
    // A salto needs the time to finish before the contact (else only the tuck).
    if (st.wantFlip) {
        const Tuning::Air::Flip& F = A.flip;
        const double T = land ? land->t - F.margin : F.max;
        st.flip = T >= F.min ? std::optional(AirFlip{0, 0, std::min(F.max, T)}) : std::nullopt;
        st.wantFlip = false;
    }
    const double wTuck = smoothstep((t - A.tExt[0]) / (A.tExt[1] - A.tExt[0]));
    const double wLand = smoothstep((A.tLand[0] - tl) / (A.tLand[0] - A.tLand[1]));
    const double wIn = smoothstep(
        t / (st.kind == AirKind::Fall && st.lead ? A.tEnter + (A.tEnterRun - A.tEnter) * st.run : A.tEnter));
    // The salto: the tuck closes in its first quarter and opens in its last third; its progress at its
    // planned rate, faster when the contact comes sooner than planned (round by flip.end s before it), at
    // most a full turn in flip.fast s.
    double sF = 0;
    if (st.flip) {
        const Tuning::Air::Flip& F = A.flip;
        const double rem = land ? land->t - F.end : std::numeric_limits<double>::infinity();
        const double du =
            std::max(dt / st.flip->durationSeconds, rem > dt ? (1 - st.flip->u) * dt / rem : 1 - st.flip->u);
        st.flip->tSeconds += dt;
        st.flip->u = std::min(1.0, st.flip->u + std::min(du, dt / F.fast));
        sF = st.flip->u;
    }
    const double tuckF = st.flip ? smoothstep(sF / 0.25) * (1 - smoothstep((sF - 0.67) / 0.33)) : 0;
    const auto legFor = [&](Side s) {
        const bool role = st.lead.has_value();
        const bool leading = role && s == *st.lead;
        const double k = role ? st.run : 0;
        const auto pick = [&](const std::array<double, 3>& n, const std::array<double, 3>& nLead,
                              const std::array<double, 3>& nTrail) {
            return role ? mix(n, leading ? nLead : nTrail, k) : n;
        };
        // Off a ledge at a run: the stride's legs drawn up as in a running jump, by the run's share.
        const std::array<double, 3> jumpL =
            mix(st.kind == AirKind::Wall ? L.extWall : pick(L.ext, L.extLead, L.extTrail),
                pick(L.tuck, L.tuckLead, L.tuckTrail), wTuck);
        const std::array<double, 3> p =
            st.kind == AirKind::Fall ? (role ? mix(L.fall, jumpL, st.run) : L.fall) : jumpL;
        return mix(mix(p, L.flip, tuckF), pick(L.land, L.landLead, L.landTrail), wLand);
    };
    // Falling - below where she left the ground - the arms go up; the landing's reach takes them later than
    // the legs.
    if (!st.y0) {
        st.y0 = in.y;
    }
    const double wUp = in.vy > 0 ? smoothstep(((in.y - *st.y0) / (100 * unitsPerCm) - A.fallArms[0]) /
                                              (A.fallArms[1] - A.fallArms[0]))
                                 : 0;
    st.wUp = std::max(wUp, std::min(st.wUp, wUp + dt / 0.15));
    const double wLandA = wLand + (smoothstep((A.fallArmsLand - tl) / A.fallArmsLand) - wLand) * st.wUp;
    const auto armFor = [&](Side s) {
        const Tuning::Air::Arms& M = A.arms;
        const std::size_t i = index(s);
        const std::array<double, 4> p = st.kind == AirKind::Fall
                                            ? mix(M.fall[i], M.tuck[i], 0.5 * (st.lead ? st.run : 0))
                                            : mix(M.ext[i], M.tuck[i], wTuck);
        return mix(mix(mix(p, M.up[i], st.wUp), M.flip[i], tuckF), M.land[i], wLandA);
    };
    const double lean0 =
        st.kind == AirKind::Fall
            ? A.lean.fall
            : (st.kind == AirKind::Wall ? A.lean.wall : A.lean.ext) * (1 - wTuck) + A.lean.tuck * wTuck;
    std::array<rig::JointParams, rig::maxBones> j = base;
    detail::leanTrunk(j, lean0 + (A.lean.land - lean0) * wLand);
    j[Spine1].x += A.curl.spine1 * tuckF;
    j[Spine2].x += A.curl.spine2 * tuckF;
    j[Spine3].x += A.curl.spine3 * tuckF;
    j[Neck].x += A.curl.neck * tuckF;
    std::array<rig::JointParams, rig::maxBones> cur{};
    for (const Side s : sides) {
        const std::array<double, 3> lg = legFor(s);
        const std::array<double, 4> am = armFor(s);
        cur[sided(ThighR, s)] = {lg[0], base[sided(ThighR, s)].y, 0};
        cur[sided(ShankR, s)] = {lg[1], 0, 0};
        cur[sided(FootR, s)] = {lg[2], 0, 0};
        cur[sided(UpperarmR, s)] = {am[0], am[1], am[2]};
        cur[sided(ForearmR, s)] = {am[3], 0, base[sided(ForearmR, s)].z};
    }
    for (const Bone b : tuning.limb) {
        const std::optional<rig::JointParams>& f = st.from[b];
        j[b] = f && wIn < 1 ? mix(*f, cur[b], wIn) : cur[b];
    }
    const auto blendIn = [&](Bone b) {
        const std::optional<rig::JointParams>& f = st.from[b];
        if (f && wIn < 1) {
            j[b] = mix(*f, j[b], wIn);
        }
    };
    for (const Bone b : tuning.trunk) {
        blendIn(b);
    }
    blendIn(Pelvis);
    forEachKeptBone(tuning, [&](Bone b) { st.current[b] = j[b]; });
    Pose pose;
    pose.joints = j;
    pose.yawDeg = in.yawDeg;
    // A salto turns the whole body forward, 2 pi over its duration, fastest in the tuck.
    if (st.flip) {
        pose.spin = -2 * pi * (sF - std::sin(2 * pi * sF) / (2 * pi));
        if (sF >= 1) {
            st.flip.reset();
            pose.spin = 0;
        }
    } else if (st.spinCarry) {
        st.spinCarry->tSeconds += dt;
        const double e = 1 - smoothstep(st.spinCarry->tSeconds / 0.18);
        pose.spin = st.spinCarry->spin * e;
        pose.tilt = st.spinCarry->tilt * e;
        if (e <= 0) {
            st.spinCarry.reset();
        }
    }
    // The centre of mass where the standing body's is over the collision box.
    Pose standing;
    standing.joints = base;
    standing.yawDeg = in.yawDeg;
    const Pose tpl = grounded(body, standing, in.x, in.y, fo);
    const math::Vec3 comT = solve(body, tpl, fo).centreOfMass;
    pose.root = tpl.root;
    pose.root = pose.root + (comT - solve(body, pose, fo).centreOfMass);
    // Leaving the ground, the pelvis height of the pose on the ground fades out over ~0.1 s, its place along
    // the box over 0.12 s.
    if (st.prevRootRel) {
        st.carry = AirCarry{*st.prevRootRel - (pose.root.y - in.y),
                            st.prevRootRelX ? *st.prevRootRelX - (pose.root.x - in.x) : 0, t};
        st.prevRootRel.reset();
    }
    if (st.carry) {
        pose.root.y += st.carry->dy * std::exp(-(t - st.carry->t0) / 0.08);
        pose.root.x += st.carry->dx * std::exp(-(t - st.carry->t0) / 0.12);
    }
    // Never below the ground (the take-off frames: plantarflexed feet over the ground the box still stands
    // on); not for ground above the box (a foot still over the ledge it walked off).
    if (in.ground) {
        const Solved r = solve(body, pose, fo);
        double pen = 0;
        for (const Side s : sides) {
            for (const Point k : {HeelR, BallR, TipR}) {
                const math::Vec3 pt = r.points[sided(k, s)];
                const std::optional<double> gy = (*in.ground)(pt.x, in.y);
                if (gy && *gy > in.y - 2 * unitsPerCm && pt.y > *gy) {
                    pen = std::max(pen, pt.y - *gy);
                }
            }
        }
        if (pen > 0) {
            pose.root.y -= pen;
        }
    }
    st.params = {tl, wLand, wTuck, st.wUp, st.flip.has_value()};
    return pose;
}

Landing landing(const Tuning& tuning, double vy, double g, double run) {
    const Tuning::Land& L = tuning.land;
    const double tf = std::max(0.0, vy) / g;
    const double h = 4.905 * tf * tf;
    const double knee = detail::lerpTable(L.knee, h);
    const double k = 1 - L.run * std::max(0.0, std::min(1.0, std::isnan(run) ? 0 : run));
    return {.heightM = h,
            .kneeDeg = knee * k,
            .kneeFullDeg = knee,
            .peakSeconds = detail::lerpTable(L.tPeak, h),
            .dropCm = k * L.legLen * (1 - std::cos(knee / 2 * pi / 180))};
}

std::optional<Absorption> landAt(const Tuning& tuning, double tSeconds, const Landing& impact) {
    const Tuning::Land& L = tuning.land;
    const double t = tSeconds;
    const double rec =
        impact.recoverySeconds && *impact.recoverySeconds != 0 && !std::isnan(*impact.recoverySeconds)
            ? *impact.recoverySeconds
            : L.rec;
    const double tp = impact.peakSeconds;
    if (t > tp + rec) {
        return std::nullopt;
    }
    // A critically damped response to the impact: the pelvis keeps the body's downward speed at contact,
    // stops at the deepest point; then a smooth recovery.
    const double k = t < tp ? (t / tp) * std::exp(1 - t / tp) : 0.5 * (1 + std::cos(pi * (t - tp) / rec));
    return Absorption{impact.dropCm * k, (impact.backCm ? *impact.backCm : L.back * impact.dropCm) * k,
                      (impact.leanDeg ? *impact.leanDeg : L.lean * impact.kneeDeg) * k};
}

} // namespace prkos::biped
