#include "prkos/motion/animator/bipedAnimator.hpp"

#include "prkos/collision/surface.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/math/spring.hpp"
#include "prkos/motion/biped/crouch.hpp"
#include "prkos/motion/platformer/params.hpp"
#include "state.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::animator {

std::optional<double> SurfaceProbe::operator()(double x, double yNear) const {
    const auto hit = collision::surfaceOnLine(solid, {x, yNear}, {0, -1}, up, down);
    if (!hit) {
        return std::nullopt;
    }
    return hit->y;
}

// The surface between the bitmap's steps: the top of each cell column averaged over a 1.5 unit window by
// its overlap (a slope's staircase becomes its line).
std::optional<double> SmoothProbe::operator()(double x, double yNear) const {
    const double w = 0.75;
    const double res = cellsPerUnit;
    const auto c0 = static_cast<long>(std::floor((x - w) * res));
    const auto c1 = static_cast<long>(std::floor((x + w) * res));
    double a = 0;
    double n = 0;
    const SurfaceProbe column{solid, up, down};
    for (long k = c0; k <= c1; ++k) {
        const double lo = std::max(x - w, static_cast<double>(k) / res);
        const double hi = std::min(x + w, static_cast<double>(k + 1) / res);
        if (hi <= lo) {
            continue;
        }
        const auto g = column((static_cast<double>(k) + 0.5) / res, yNear);
        if (!g) {
            continue;
        }
        a += *g * (hi - lo);
        n += hi - lo;
    }
    if (n > 0) {
        return a / n;
    }
    return std::nullopt;
}

// The wall's surface at a height on `side` of the box at x: the first solid point out from inside the box,
// within `reach` units of its side.
std::optional<double> WallProbe::operator()(double yy) const {
    for (int k = 0; k <= (reach + 2) * 4; ++k) {
        const double xx = x + side * (halfWidth - 2 + k * 0.25);
        if (solid(xx, yy)) {
            return xx - side * 0.125;
        }
    }
    return std::nullopt;
}

namespace detail {

using biped::Side;

std::optional<double> ground(Context& c, double x) {
    return c.groundAt(x, c.y);
}

std::optional<biped::Absorption> sumBrake(const State& s) {
    std::optional<biped::Absorption> sum;
    for (const auto* k : {s.brake ? &s.brake->k : nullptr, s.absorb ? &s.absorb->k : nullptr}) {
        if (k && *k) {
            if (!sum) {
                sum = biped::Absorption{0, 0, 0};
            }
            sum->dropCm += (*k)->dropCm;
            sum->backCm += (*k)->backCm;
            sum->leanDeg += (*k)->leanDeg;
        }
    }
    return sum;
}

std::optional<biped::Absorption> withCarry(const State& s, const std::optional<biped::Absorption>& b) {
    const auto& c = s.carry;
    const double k =
        c ? (c->T && *c->T != 0 ? 1 - math::smoothstep(c->t / *c->T) : std::exp(-c->t / 0.12)) : 0;
    if (c && k > 1e-3) {
        return biped::Absorption{(b ? b->dropCm : 0) + c->dy * k, (b ? b->backCm : 0) + c->back * k,
                                 b ? b->leanDeg : 0};
    }
    return b;
}

rig::JointParams paramOf(const biped::Body& body, const biped::Pose& pose, int bone) {
    if (pose.hasRotation(bone)) {
        return rig::quatToParams(body.bone(static_cast<biped::Bone>(bone)),
                                 pose.rotations[static_cast<std::size_t>(bone)]);
    }
    return pose.joints[static_cast<std::size_t>(bone)];
}

// The ankles of the standing template on the ground under the box.
Feet tplFeet(Context& c) {
    if (c.in.overlay.drawn != nullptr) {
        return standingFeet(c);
    }
    biped::Pose base;
    base.joints = c.stand;
    base.yawDeg = c.S.yaw;
    const biped::Solved rt = biped::solve(c.body, biped::grounded(c.body, base, c.x, c.y, c.opts), c.opts);
    Feet out{};
    for (const Side s : biped::sides) {
        const math::Vec3 a = rt.bones[biped::sided(biped::ShankR, s)].end;
        std::optional<double> best;
        for (const double px :
             {rt.points[biped::sided(biped::HeelR, s)].x, rt.points[biped::sided(biped::BallR, s)].x}) {
            if (const auto g = ground(c, px)) {
                best = best ? std::min(*best, *g) : *g;
            }
        }
        out[biped::index(s)] = best ? math::Vec3{a.x, a.y + *best - c.y, a.z} : a;
    }
    return out;
}

// The feet where the air pose put them (moved with the box), on the ground below.
Feet landedFeet(Context& c) {
    if (c.in.overlay.drawn != nullptr) {
        return landingFeet(c, *c.in.overlay.drawn);
    }
    const Feet tf = tplFeet(c);
    const biped::Solved ra = biped::solve(c.body, c.S.lastPose.value_or(biped::Pose{}), c.opts);
    const double farthest = 30; // cm
    const double dir = c.p.facing < 0 ? -1 : 1;
    Feet out{};
    for (const Side s : biped::sides) {
        const std::size_t i = biped::index(s);
        const math::Vec3 a0 = ra.bones[biped::sided(biped::ShankR, s)].end;
        const math::Vec3 a{a0.x + c.x - c.S.lastX, a0.y, a0.z};
        const auto gt = ground(c, tf[i].x);
        const double dh = tf[i].y - (gt ? *gt : c.y);
        std::optional<double> best;
        for (const double px : {a.x - dir * 6 * c.unit, a.x + dir * 12 * c.unit}) {
            if (const auto g = ground(c, px)) {
                best = best ? std::min(*best, *g) : *g;
            }
        }
        out[i] = best && std::abs(a.x - c.x) < farthest * c.unit ? math::Vec3{a.x, *best + dh, a.z} : tf[i];
    }
    return out;
}

// The pelvis where the old generator left it relative to the box, against the new one's first pose.
std::optional<Carry> carryOf(Context& c, const biped::Pose& p0, bool up) {
    if (!c.S.lastPose) {
        return std::nullopt;
    }
    const double dx = (c.S.lastPose->root.x - c.S.lastX) - (p0.root.x - c.x);
    const double dy = (c.S.lastPose->root.y - c.S.lastY) - (p0.root.y - c.y);
    Carry k;
    k.dy = up ? dy / c.unit : std::max(0.0, dy / c.unit);
    k.back = -dx * c.dirF / c.unit;
    if (std::abs(k.dy) + std::abs(k.back) > 0.5) {
        return k;
    }
    return std::nullopt;
}

// The turn a pose has left to upright (rad, about her lateral axis): a salto forward goes on round forward
// once past its first 60 degrees, else back.
double residualSpin(const biped::Pose& pose) {
    const double pi = std::numbers::pi;
    double sp = std::fmod(biped::spinOf(pose), 2 * pi);
    if (std::abs(sp) > pi) {
        sp -= (sp > 0 ? 1.0 : sp < 0 ? -1.0 : 0.0) * 2 * pi;
    }
    if (sp < -pi / 3) {
        sp += 2 * pi;
    }
    return sp;
}

platformer::WalkCycle walkCycleOf(const Context& c, double metresPerSecond) {
    const biped::GaitCycle g = biped::gaitCycle(c.body, c.tu(), metresPerSecond);
    return {g.frequencyHz, g.lengthCm, g.duty};
}

biped::Landing exitLanding(double drop, double back, double lean, double recoverySeconds) {
    biped::Landing l;
    l.peakSeconds = 0;
    l.dropCm = drop;
    l.recoverySeconds = recoverySeconds;
    l.backCm = back;
    l.leanDeg = lean;
    return l;
}

} // namespace detail

using namespace detail;

BipedAnimator::BipedAnimator(const biped::Body& body, Tunings tunings)
    : body_(body), tunings_(tunings), state_(std::make_unique<State>(tunings)) {
    state_->batIndex = body.attachment("bat");
}
BipedAnimator::BipedAnimator(BipedAnimator&&) noexcept = default;
BipedAnimator::~BipedAnimator() = default;

Move BipedAnimator::move() const {
    return state_->mode;
}

SeenCues BipedAnimator::seenCues() const {
    return state_->seen;
}

void BipedAnimator::skipCues(SeenCues seen) {
    state_->seen = seen;
}

void takeClimbPhase(const Frame& frame, platformer::Body& body, StepBlend& blend) {
    if (frame.climbBegins) {
        body.climbPhase = frame.climbBegins->now;
        blend.previousClimbPhase = frame.climbBegins->previous;
    }
}

const biped::GaitFoot* BipedAnimator::gaitFoot(biped::Side side) const {
    return move() == Move::Gait ? &state_->gait.feet[biped::index(side)] : nullptr;
}

const biped::SwingState& BipedAnimator::swingState() const {
    return state_->swing;
}

platformer::WalkCycle BipedAnimator::walkCycle(double metresPerSecond) const {
    const biped::GaitCycle g = biped::gaitCycle(body_, tunings_.motion, metresPerSecond);
    return {g.frequencyHz, g.lengthCm, g.duty};
}

namespace {

// The body's facing, the box and speed as drawn between the last two steps, and the yaw, the
// exertion, the stop's and the landing's absorption, the crouch's spring.
void yawAndSpeed(Context& c) {
    State& S = c.S;
    const platformer::Body& p = c.p;
    const double dt = c.dt;
    if (p.climb) {
        S.climbSide = p.climb->side;
    }
    if (p.slide) {
        S.slideSide = p.slide->side;
    }
    const int sideForYaw = (S.mode == Move::Climb || (c.climbs && p.onGround)) ? S.climbSide
                           : S.mode == Move::Slide                             ? S.slideSide
                                                                               : p.facing;
    const double target = sideForYaw < 0 ? -180 : 0;
    S.yawTarget = target;
    S.simT += dt;
    // Not in a roll: it goes on the way it started. Off the ground a critically damped spring; on the
    // ground the quicker first-order follow. Nor in the aerial off a wall: its twist turns her.
    if (S.mode != Move::Roll && !(S.mode == Move::Cartwheel && S.cart.back)) {
        const double y0 = S.yaw;
        if (S.mode == Move::Air || S.mode == Move::Wall || S.mode == Move::Cartwheel) {
            const double w = 16;
            const int n = static_cast<int>(std::ceil(dt / 0.01));
            const double h = dt / n;
            double v = S.yawV;
            for (int i = 0; i < n; ++i) {
                v += std::clamp(w * w * (target - S.yaw) - 2 * w * v, -15000.0, 15000.0) * h;
                S.yaw += v * h;
            }
        } else {
            S.yaw += (target - y0) * (1 - std::exp(-dt / 0.05));
        }
        if (std::abs(target - S.yaw) < 0.5 && std::abs(S.yawV) < 30) {
            S.yaw = target;
        }
        S.yawV = dt > 0 ? (S.yaw - y0) / dt : 0;
    }
    // The speed she moves at: what she covered over the frame as drawn is no more than the physics' speed.
    const double moved = S.lastBoxX && dt > 0 ? std::abs(c.x - *S.lastBoxX) / dt : std::abs(c.vx);
    S.lastBoxX = c.x;
    c.sp = std::min(std::abs(c.vx), moved * 1.1 + 2);
    const auto& rec = c.tu().idle.recovery;
    S.exertion = c.sp > rec.runSpeed * c.PL.runSpeed ? std::min(1.0, S.exertion + dt / rec.rise)
                                                     : S.exertion * std::exp(-dt / rec.tau);
    // The stop: the speed of the last ~0.15 s sets the absorption, which carries into a gait that starts
    // again during it.
    const double vPrev = S.vRecent;
    S.vRecent = std::max(c.sp, vPrev * std::exp(-dt / 0.15));
    const bool continuing = c.in.move * c.vx > 0 && p.onGround && !c.climbs && !p.slide;
    if (S.mode != Move::Gait || !continuing || p.crouching) {
        S.pace.reset();
    } else if (S.walking != c.in.walk) {
        S.pace = PaceChange{S.gait.params.runK, 0};
    }
    S.walking = c.in.walk;
    if (!S.brake && !(continuing && c.in.walk) && S.mode == Move::Gait && p.onGround && c.sp < vPrev - 30 &&
        biped::brakeAt(c.tu(), 0.01, vPrev * 0.04)) {
        S.brake = StopAbsorb{0, vPrev * 0.04, std::nullopt};
    }
    if (S.brake) {
        S.brake->t += dt;
        S.brake->k = biped::brakeAt(c.tu(), S.brake->t, S.brake->v);
        if (!S.brake->k) {
            S.brake.reset();
        }
    }
    if (S.absorb) {
        S.absorb->t += dt;
        S.absorb->k = biped::landAt(c.tu(), S.absorb->t, S.absorb->L);
        if (!S.absorb->k) {
            S.absorb.reset();
        }
    }
    c.brake = sumBrake(S);
    // Crouching: k follows the physics' crouch through a critically damped spring.
    const math::Spring r = math::springStep({S.crouchK, S.crouchV}, p.crouching ? 1 : 0, 16, 1, dt);
    S.crouchK = std::clamp(r.x, 0.0, 1.0);
    S.crouchV = r.v;
}

// What stands and holds in the generator's pose.
Frame::Support supportOf(const Context& c, const biped::Pose& pose) {
    const State& S = c.S;
    Frame::Support out;
    std::array<std::optional<bool>, 2> hands{}; // on something; whether the hand stands there
    if (c.p.ledge) {
        hands[biped::index(Side::Left)] = false;
    } else if (S.mode == Move::Wall) {
        hands[biped::index(S.wall.params.arm)] = false;
    }
    const bool climbs = S.mode == Move::Climb && S.climb.stabShare.value_or(0) > 0;
    for (const Side side : biped::sides) {
        const std::size_t i = biped::index(side);
        out.feetStand[i] = S.mode == Move::Gait ? S.gait.feet[i].stance
                           : S.mode == Move::Climb
                               ? S.climb.feetState[i].stance
                               : S.mode == Move::Idle && c.p.onGround &&
                                     !(S.settle[i] && S.settle[i]->tSeconds > 0 &&
                                       S.settle[i]->tSeconds < S.settle[i]->durationSeconds);
        const auto& hand = side == Side::Right ? S.climb.knob : S.climb.palm;
        if (climbs && hand) {
            hands[i] = hand->stance;
        }
    }
    if (hands[0] || hands[1]) {
        const biped::Solved solved = biped::solve(c.body, pose, c.opts);
        for (const Side side : biped::sides) {
            if (const auto stands = hands[biped::index(side)]) {
                out.arms[biped::index(side)] = {{solved.bones[biped::sided(biped::UpperarmR, side)],
                                                 solved.bones[biped::sided(biped::ForearmR, side)],
                                                 solved.bones[biped::sided(biped::HandR, side)]},
                                                *stands};
                if (c.p.ledge && side == Side::Left) {
                    // The hand must not follow the offset caused by clavicle rhythm or joint limits.
                    auto& arm = out.arms[biped::index(side)]->bones;
                    const auto wrist = ledgeWrist(c, arm[0].start);
                    arm[2].end = arm[2].end + (wrist - arm[2].start);
                    arm[1].end = arm[2].start = wrist;
                }
            }
        }
    }
    return out;
}

} // namespace

const Frame& BipedAnimator::update(const Input& in) {
    State& S = *state_;
    const platformer::Body& p = in.body;
    S.tuning = tunings_.motion;
    S.tuning.crouch.depth = platformer::crouchDepthForHeight(in.model.params.crouchHeight);
    static const Joints standJoints = biped::namedPose("stand");

    Frame& out = frame_;
    out.landed.reset();
    out.swingContact.reset();
    out.swingEvents = {};
    out.tookOff = false;
    out.climbBegins.reset();
    out.restarted = false;

    const double a = in.blend.alpha;
    const math::Vec2 drawn = in.blend.drawn(p);
    const math::Vec2 pv = in.blend.previousVelocity;
    Context c(in, body_, tunings_, S, out, standJoints);
    c.x = drawn.x;
    c.y = drawn.y;
    c.vx = pv.x + (p.velocity.x - pv.x) * a;
    c.vy = pv.y + (p.velocity.y - pv.y) * a;
    c.dt = in.dtSeconds;
    c.dirF = p.facing < 0 ? -1 : 1;
    c.unit = body_.unitsPerCm();
    c.opts.cheat = in.overlay.cheat;

    const Move startMove = S.mode;
    c.climbs = climbs(c);
    yawAndSpeed(c);
    biped::GaitInput& g = c.gin;
    g.x = c.x;
    g.y = c.y;
    g.vx = c.vx;
    g.dtSeconds = c.dt;
    g.yawDeg = S.yaw;
    g.cheat = in.overlay.cheat;
    g.base = standJoints;
    // (a step down a slope ends far below her, as far as a slope she runs down goes; what is lower is past
    // a ledge, where the feet stay at her level)
    const auto ahead = [&](double x, double yNear) -> std::optional<double> {
        constexpr double sight = 24, steepest = .8;
        const double down = std::max(sight, steepest * std::abs(x - c.x));
        const auto y = S.gait.downhill > 0 ? SmoothProbe{in.solid, in.solidCellsPerUnit, 16, down}(x, yNear)
                                           : SurfaceProbe{in.solid, 16, down}(x, yNear);
        return y && *y - c.y <= down ? y : std::nullopt;
    };
    g.ground = biped::GroundQuery(ahead);
    g.brake = c.brake;
    g.stepDown = c.PL.stepUp + 1;
    g.gripK = S.gripK;
    g.crouch = S.crouchK;
    g.swingOverCm = in.overlay.drawn != nullptr ? 3 : 0;
    g.styleLevel = tunings_.style.actionLevel(in.overlay.styleLevel);

    S.climbPhaseNow.reset();
    handOvers(c);
    biped::Pose pose = saneOrAfresh(c, generate(c));
    layers(c, pose);
    keepWithBox(c, pose);
    const biped::Pose styled = biped::applyStyle(body_, c.tu(), tunings_.style, S.style, pose, c.dt,
                                                 {.level = in.overlay.styleLevel, .base = standJoints});
    S.prev2 = S.lastPose ? std::optional<biped::SlopeFrameBefore>(biped::SlopeFrameBefore{*S.lastPose, c.dt})
                         : std::nullopt;
    S.lastPose = pose;
    S.lastX = c.x;
    S.lastY = c.y;
    out.pose = overlays(c, styled);
    out.solved = biped::solve(body_, out.pose, c.opts);
    out.move = S.mode;
    out.yawDeg = S.yaw;
    out.yawTargetDeg = S.yawTarget;
    out.roll.reset();
    if (S.mode == Move::Roll) {
        out.roll = {S.roll.u, S.roll.params.durationSeconds * (1 - S.roll.u), S.rollChain};
    }
    out.support = in.overlay.supportWanted ? supportOf(c, pose) : Frame::Support{};
    out.exertion = S.exertion;
    out.moveChanged = S.mode != startMove;
    return out;
}

} // namespace prkos::animator
