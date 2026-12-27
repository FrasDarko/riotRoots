// Runs the generator the hand-overs chose and keeps what the next hand-over needs from it (its feet).
#include "prkos/math/easing.hpp"
#include "prkos/motion/platformer/jumpCurve.hpp"
#include "prkos/motion/platformer/step.hpp"
#include "prkos/motion/rig/ik.hpp"
#include "state.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::animator::detail {
namespace {

using biped::Side;

std::optional<Feet> feetOf(const std::array<biped::GaitFoot, 2>& f) {
    return Feet{f[0].ankle.value_or(math::Vec3{}), f[1].ankle.value_or(math::Vec3{})};
}

double ledgePhase(const Context& c, const platformer::Ledge& lip) {
    const double elapsed = lip.elapsed - (1 - c.in.blend.alpha) * platformer::fixedStepSeconds;
    return std::clamp(elapsed / lip.duration, 0., 1.);
}

// The empty hand takes the weight while the bat trails behind. All targets are relative to the
// lip, not to the moving box. A shallow miss needs only a high step and a brief palm plant.
biped::Pose ledgePose(const Context& c, const platformer::Ledge& lip) {
    const double cm = c.unit, side = lip.side;
    const double u = ledgePhase(c, lip);
    const auto phase = [u](double from, double to) { return math::smoothstep((u - from) / (to - from)); };
    const double height = (lip.from.y - lip.edge.y) / cm;
    const double hang = math::smoothstep((height - 35) / 110);
    const double lift = phase(.14, .59), across = phase(.46, .95), stand = phase(.66, 1);
    const auto at = [&](double ahead, double up, double z = 0.) {
        return math::Vec3{lip.edge.x + side * ahead * cm, lip.edge.y - up * cm, z};
    };
    const double hip = math::lerp(std::clamp(84 - height, -68., 19.), 32., lift) + 60 * stand;
    const double lean = math::lerp(65 - 45 * hang, 72., lift) - 58 * stand;
    biped::Pose pose;
    pose.joints = c.stand;
    pose.yawDeg = side > 0 ? 0 : -180;
    pose.root = at(-43 + 83 * across, hip);
    pose.joints[biped::Pelvis] = {.34 * lean, 0, 0};
    pose.joints[biped::Spine1] = {.28 * lean, 0, 0};
    pose.joints[biped::Spine2] = {.22 * lean, 0, 0};
    pose.joints[biped::Spine3] = {.16 * lean, 0, 0};
    pose.joints[biped::Neck] = {-.58 * lean, 0, 0};
    pose.joints[biped::UpperarmR] = {-38 + 32 * stand, 26, 0};
    pose.joints[biped::ForearmR] = {24 + 18 * stand, 0, 40};
    const biped::Solved base = biped::solve(c.body, pose, c.opts);
    const auto reach = [&](biped::Bone upper, biped::Bone lower, math::Vec3 target, math::Vec3 pole,
                           double bend) {
        const auto limb = rig::twoBone(c.body.skeleton(), base, upper, lower, target, pole, bend);
        pose.setRotation(upper, limb.upper);
        pose.setRotation(lower, limb.lower);
    };
    const auto shoulder = base.bones[biped::UpperarmL].start;
    const auto wrist = ledgeWrist(c, shoulder);
    const auto arm = math::normalized(wrist - shoulder);
    reach(biped::UpperarmL, biped::ForearmL, wrist, {-side * arm.y, side * arm.x, side * .55}, -1);
    pose.curl[biped::index(Side::Left)] = .25 + .45 * hang * (1 - lift);
    // Fold the leading knee first, bring the toes clear of the edge, then plant the foot.
    for (Side s : biped::sides) {
        const auto thigh = biped::sided(biped::ThighR, s);
        const bool front = s == Side::Right;
        const double tuck = front ? phase(.1, .47) : phase(.27, .73);
        const double over = front ? phase(.39, .72) : phase(.58, .98);
        const double down = front ? phase(.57, .76) : phase(.8, .99);
        const double x = math::lerp(front ? -53. : -79., front ? 52. : 26., over);
        const double y = std::min(hip - 17, math::lerp(hip - (front ? 51 : 75), front ? 28. : 24., tuck) -
                                                (front ? 21 : 17) * down);
        reach(thigh, biped::sided(biped::ShankR, s), at(x, y, base.bones[thigh].start.z),
              {side, -.32, front ? -.25 : .25}, 1);
        pose.joints[biped::sided(biped::FootR, s)] = {28 * (1 - down), 0, 0};
    }
    return pose;
}

biped::Pose wallPose(Context& c) {
    State& S = c.S;
    const platformer::Body& p = c.p;
    const double side = p.lastWallSide != 0 ? p.lastWallSide : p.facing;
    const WallProbe surf{c.in.solid, c.PL.width / 2, c.x, side, 16}; // (a leaning wall's, at her hands)
    biped::WallInput in;
    in.x = c.x;
    in.y = c.y;
    in.side = side;
    in.surface = biped::WallQuery(surf);
    in.edge = c.x + side * c.PL.width / 2;
    in.dtSeconds = c.dt;
    in.yawDeg = S.yaw;
    in.cheat = c.in.overlay.cheat;
    in.base = c.stand;
    in.projection = c.in.overlay.projection;
    const biped::Pose pose = c.in.overlay.bracedSlide ? biped::bracedSlide(c.body, S.wall, in)
                                                      : biped::wall(c.body, c.tu(), S.wall, in);
    S.vyAir = p.velocity.y;
    return pose;
}

biped::Pose climbPose(Context& c) {
    State& S = c.S;
    const platformer::Body& p = c.p;
    // The climb's cycle (the gait's where the ground is nearly level, the climb's rhythm where it is steep).
    const auto walk = [&](double v) { return walkCycleOf(c, v); };
    const double phase = S.climbPhaseNow
                             ? *S.climbPhaseNow
                             : c.in.blend.previousClimbPhase +
                                   (p.climbPhase - c.in.blend.previousClimbPhase) * c.in.blend.alpha;
    const auto cycle = platformer::climbCycle(p, c.in.model, walk, phase);
    const platformer::ClimbRhythm& rhythm = c.in.model.climbRhythm;
    std::optional<biped::SlopeCycle> slopeCycle;
    const auto ahead = [&](double from, double span) { return cycle->ahead(rhythm, from, span); };
    const auto phaseAt = [&](double share) { return cycle->phaseAt(rhythm, share); };
    const auto push = [&](double at) { return cycle->push(rhythm, at); };
    if (cycle) {
        slopeCycle = biped::SlopeCycle{cycle->phase,
                                       cycle->lengthCm,
                                       cycle->frequencyHz,
                                       cycle->speedMetresPerSecond,
                                       cycle->duty,
                                       ahead,
                                       phaseAt,
                                       push};
    }
    biped::SlopeInput in;
    in.gripK = S.gripK;
    in.x = c.x;
    in.y = c.y;
    in.side = S.climbSide != 0 ? S.climbSide : p.facing;
    in.surface = biped::GroundQuery(c.smooth);
    in.dtSeconds = c.dt;
    in.yawDeg = S.yaw;
    in.cheat = c.in.overlay.cheat;
    in.base = c.stand;
    in.projection = c.in.overlay.projection;
    in.cycle = slopeCycle;
    if (p.climb) {
        in.angleDeg = p.climb->angleDeg;
    }
    in.styleLevel = c.gin.styleLevel;
    in.inBox = c.in.overlay.drawn != nullptr;
    const biped::SlopeResult r = biped::slope(c.body, c.tu(), S.climb, in);
    S.lastFeet = S.climb.feet;
    return r.pose;
}

biped::Pose cartPose(Context& c) {
    State& S = c.S;
    const platformer::Body& p = c.p;
    const double dir = S.cart.dir;
    const WallProbe ahead{c.in.solid, c.PL.width / 2, c.x, dir, 40};
    const WallProbe back{c.in.solid, c.PL.width / 2, c.x, -dir, 24};
    biped::CartwheelInput in;
    in.x = c.x;
    in.y = c.y;
    in.vx = c.vx;
    in.vy = c.vy;
    in.g = c.PL.gravity;
    in.maxFall = c.PL.maxFallSpeed;
    in.dtSeconds = c.dt;
    in.yawDeg = S.yaw;
    in.cheat = c.in.overlay.cheat;
    in.base = c.stand;
    in.ground = biped::GroundQuery(c.groundAt);
    in.halfWidth = c.PL.width / 2 - 1;
    in.onGround = p.onGround;
    in.lag = p.position.y + p.drawnBelow - c.y;
    in.wall = biped::CartwheelWall{dir, biped::WallQuery(ahead)};
    in.wallBack = biped::CartwheelWall{-dir, biped::WallQuery(back)};
    const biped::Pose pose = biped::cartwheel(c.body, c.tu(), S.cart, in);
    S.lastFeet = S.cart.feet;
    if (!p.onGround) {
        S.vyAir = p.velocity.y;
    }
    if (S.cart.back) {
        const double y0 = S.yaw;
        S.yaw = S.cart.yawDeg;
        S.yawV = c.dt > 0 ? (S.yaw - y0) / c.dt : 0;
    }
    return pose;
}

biped::Pose rollPose(Context& c) {
    State& S = c.S;
    const platformer::Body& p = c.p;
    // In the air (off a slope) the ground is no lower than the box's bottom: the roll goes with the box.
    const double y = c.y;
    const auto lifted = [&](double xx, double yn) -> std::optional<double> {
        const auto g = c.surfaceRoll(xx, yn);
        return g ? std::min(*g, y) : y;
    };
    biped::RollInput in;
    in.x = c.x;
    in.y = c.y;
    in.vx = c.vx;
    in.dtSeconds = c.dt;
    in.yawDeg = S.yaw;
    in.cheat = c.in.overlay.cheat;
    in.base = c.stand;
    in.ground = p.onGround ? biped::GroundQuery(c.groundAt) : biped::GroundQuery(lifted);
    in.air = !p.onGround;
    in.seconds = S.rollChain ? 0 : c.in.overlay.rollSeconds; // (down a slope she rolls as fast as she goes)
    const biped::Pose pose = biped::roll(c.body, c.tu(), S.roll, in);
    S.lastFeet = S.roll.feet;
    return pose;
}

biped::Pose airPose(Context& c) {
    State& S = c.S;
    const platformer::Body& p = c.p;
    // The vertical speed the jump's curve holds, stepped on a copy.
    platformer::JumpState copy;
    const auto path = [&](int step, double dt) -> std::optional<double> {
        if (step == 0 && p.jump) {
            copy = *p.jump;
        }
        return c.in.model.jumpCurves.verticalSpeed(copy, dt);
    };
    biped::AirInput in;
    in.x = c.x;
    in.y = c.y;
    in.vx = c.vx;
    in.vy = c.vy;
    in.g = c.PL.gravity;
    in.maxFall = c.PL.maxFallSpeed;
    in.halfWidth = c.PL.width / 2 - 1;
    if (p.jump) {
        in.vyPath = biped::FunctionRef<std::optional<double>(int, double)>(path);
    }
    in.dtSeconds = c.dt;
    in.yawDeg = S.yaw;
    in.cheat = c.in.overlay.cheat;
    in.base = c.stand;
    in.ground = biped::GroundQuery(c.groundAt);
    const biped::Pose pose = biped::air(c.body, c.tu(), S.air, in);
    S.vyAir = p.velocity.y;
    return pose;
}

biped::Pose gaitPose(Context& c) {
    State& S = c.S;
    if (S.carry) {
        S.carry->t += c.dt;
        if (S.carry->t > 0.8) {
            S.carry.reset();
        }
    }
    biped::GaitInput gc = c.gin;
    gc.brake = withCarry(S, c.brake);
    // Keep the stride clock running. The weight transfer has its own duration, so a
    // deceleration cannot leave a sprinter's pose waiting for a full walking step.
    if (S.pace) {
        PaceChange& change = *S.pace;
        change.seconds += c.dt;
        const double target = S.walking ? 0 : 1;
        const double u = std::min(1.0, change.seconds / (S.walking ? 0.16 : 0.19));
        S.gait.runK = change.runFrom + (target - change.runFrom) * math::smoothstep(u);
        S.gait.runTarget = target;
        gc.changingPace = true;
        // The push and the catch belong to the supporting leg. Carry the upper body
        // through the transfer even if the change started in flight.
        const double k = math::bell(u) * std::abs(target - change.runFrom);
        const double push = k * (0.5 + gc.styleLevel);
        if (!gc.brake) {
            gc.brake = biped::Absorption{};
        }
        gc.brake->leanDeg += (S.walking ? -5 : 8) * push;
        const double support = S.gait.feet[0].stance || S.gait.feet[1].stance ? 1 : 0;
        change.support += (support - change.support) * (1 - std::exp(-c.dt / 0.035));
        gc.brake->dropCm += (S.walking ? 3 : 2) * change.support * push;
        // Keep the hip rate limit through the first new contact after a flight.
        if (change.seconds >= 0.27) {
            S.pace.reset();
        }
    }
    // A moment in the air (a bump, the first 0.06 s off a ledge): the gait goes on with the box.
    gc.air = !c.p.onGround;
    const biped::Pose pose = biped::gait(c.body, c.tu(), S.gait, gc);
    S.lastFeet = feetOf(S.gait.feet);
    return pose;
}

biped::Pose idlePose(Context& c) {
    State& S = c.S;
    for (auto& s : S.settle) {
        if (s) {
            s->tSeconds += c.dt;
        }
    }
    if (S.anchors && std::abs(((*S.anchors)[0].x + (*S.anchors)[1].x) / 2 - c.x) > 12) {
        S.anchors.reset();
        S.settle = {};
    }
    if (!S.anchors && c.p.onGround) {
        S.anchors = tplFeet(c);
    }
    stepIntoStand(c);
    const auto idleAt = [&](const std::optional<biped::Absorption>& b) {
        biped::IdleInput in;
        in.timeSeconds = S.simT;
        in.yawDeg = S.yaw;
        in.x = c.x;
        in.y = c.y;
        in.exertion = S.exertion;
        in.cheat = c.in.overlay.cheat;
        in.base = c.stand;
        in.crouch = S.crouchK;
        if (S.anchors) {
            in.anchors = {(*S.anchors)[0], (*S.anchors)[1]};
        }
        in.settle = S.settle;
        in.brake = b;
        return biped::idle(c.body, c.tu(), S.idle, in);
    };
    if (S.handover != Handover::None) {
        S.carry = carryOf(c, idleAt(c.brake), S.handover == Handover::Up);
        S.handover = Handover::None;
        if (S.carry && S.handoverT) {
            S.carry->T = *S.handoverT;
        }
        S.handoverT.reset();
    } else if (S.carry) {
        S.carry->t += c.dt;
        if (S.carry->t > 0.8) {
            S.carry.reset();
        }
    }
    const biped::Pose pose = idleAt(withCarry(S, c.brake));
    // A foot still stepping to its anchor: where it is drawn.
    bool stepping = false;
    for (const auto& s : S.settle) {
        stepping = stepping || (s && s->tSeconds < s->durationSeconds);
    }
    if (stepping) {
        const biped::Solved rt = biped::solve(c.body, pose, c.opts);
        S.lastFeet = Feet{rt.bones[biped::ShankR].end, rt.bones[biped::ShankL].end};
    } else {
        S.lastFeet = S.anchors;
    }
    return pose;
}

} // namespace

math::Vec3 ledgeWrist(const Context& c, math::Vec3 shoulder) {
    const auto& lip = *c.p.ledge;
    const double release = math::smoothstep((ledgePhase(c, lip) - .47) / .42);
    const math::Vec3 grip{lip.edge.x + lip.side * 3 * c.unit, lip.edge.y - 5 * c.unit, shoulder.z};
    const auto lead = shoulder + math::Vec3{lip.side * 44 * c.unit, 28 * c.unit, 0};
    return math::lerp(grip, lead, release);
}

biped::Pose generate(Context& c) {
    if (c.p.ledge) {
        c.S.vyAir = 0;
        return ledgePose(c, *c.p.ledge);
    }
    State& S = c.S;
    switch (S.mode) {
    case Move::Wall:
        return wallPose(c);
    case Move::Climb:
        return climbPose(c);
    case Move::Slide: {
        const platformer::Body& p = c.p;
        biped::SlideInput in;
        in.x = c.x;
        in.y = c.y;
        in.side = S.slideSide != 0 ? S.slideSide : p.facing;
        in.surface = biped::GroundQuery(c.surface40);
        in.dtSeconds = c.dt;
        in.yawDeg = S.yaw;
        in.cheat = c.in.overlay.cheat;
        in.base = c.stand;
        in.projection = c.in.overlay.projection;
        const biped::Pose pose = biped::slide(c.body, c.tu(), S.slide, in);
        S.lastFeet = S.slide.feet;
        return pose;
    }
    case Move::Cartwheel:
        return cartPose(c);
    case Move::Roll:
        return rollPose(c);
    case Move::Air:
        return airPose(c);
    case Move::Gait:
        return gaitPose(c);
    case Move::Idle:
        break;
    }
    return idlePose(c);
}

} // namespace prkos::animator::detail
