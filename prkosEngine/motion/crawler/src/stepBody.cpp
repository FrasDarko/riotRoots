// The body: holding on and letting go, its move over its feet or its fall, its springs, the gait's clock.
#include "hull.hpp"
#include "stepper.hpp"

#include "prkos/collision/surface.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/math/rigidFit.hpp"
#include "prkos/math/spring.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace prkos::crawler::detail {
namespace {
// The same boundary separates jumping off the floor from releasing a steep face.
constexpr double floorCosine = 0.8;
} // namespace

std::size_t Stepper::standing() const {
    std::size_t n = 0;
    for (const FootState& F : st_.feet) {
        n += F.mode == FootMode::Stance ? 1 : 0;
    }
    return n;
}

// Commit to the last stride at the press, before the drive brakes for the lip.
// A gallop's running strip can support a push even between two touchdowns.
void Stepper::tryJump() {
    if (!st_.jump) {
        if (dt_ <= 0 || inp_.gravity <= 0 || st_.air || up0_.y > -floorCosine || st_.driveVelocity.x == 0 ||
            (!st_.striding && static_cast<int>(standing()) < drive_.keep)) {
            return;
        }
        auto& jump = st_.jump.emplace();
        jump.speed = std::sqrt(2 * inp_.gravity * inp_.jumpHeight);
        jump.run = st_.driveVelocity.x;
        const Vec2 end = st_.centre + st_.driveVelocity * State::Jump::gatherSeconds;
        const double ride = rig_.rideHeightCm * unitsPerCm;
        for (std::size_t i = 0; i < legCount; ++i) {
            const auto& leg = rig_.legs[i];
            // The trailing pair gather nearer the hips to drive the case up and forward.
            const double span = leg.forward * jump.run < 0 ? 0.62 : 1.05;
            const double x = math::lerp(leg.hip.x, leg.neutral.x, span);
            const Vec2 target = end + forward0_ * (x * unitsPerCm) - up0_ * ride;
            jump.footholds[i] = collision::surfaceOnLine(solid_, target, up0_, 0.6 * ride, 0.6 * ride);
        }
    }
    auto& jump = *st_.jump;
    jump.seconds += dt_;
    if (st_.air || jump.seconds <= 1e-9) {
        return;
    }
    if (up0_.y > -floorCosine || inp_.gravity <= 0) {
        st_.jump.reset();
        return;
    }
    st_.air = true;
    st_.striding = false;
    // fall() applies a full tick of gravity before moving. Offset half a tick so
    // the centre follows the requested parabola at the simulation sample times.
    st_.fallVelocity = {jump.run, -jump.speed - 0.5 * inp_.gravity * dt_};
    st_.noGripSeconds = jump.speed / inp_.gravity;
    for (auto& foot : st_.feet) {
        foot.stride.reset();
        foot.pendingPhase.reset();
        foot.hasSupport = false;
    }
}

// Holding on: on `keep` standing feet at least (fewer for 0.05 s: it falls); "let go" lets go of
// everything, pushed off.
void Stepper::holdOn() {
    const bool letGo = inp_.letGo && !st_.letGoHeld; // pressed, not held
    st_.letGoHeld = inp_.letGo;
    if (letGo && !st_.air && up0_.y > -floorCosine) {
        st_.jump.reset();
        st_.air = true;
        st_.noGripSeconds = drive_.noGripSeconds;
        st_.striding = false;
        st_.fallVelocity = {st_.driveVelocity.x + up0_.x * drive_.letGoSpeed,
                            st_.driveVelocity.y + up0_.y * drive_.letGoSpeed};
    }
    // Lying on the level, its case on a floor, it stands up from there: its feet step to footholds.
    const bool rest = st_.resting;
    st_.resting = false;
    const auto held = [&] {
        return rest || (st_.striding ? standing() > 0 : static_cast<int>(standing()) >= drive_.keep);
    };
    st_.offSupportSeconds = held() ? 0 : st_.offSupportSeconds + dt_;
    // A verified running strip permits a short suspension during a lead change.
    const double suspension = st_.striding ? 0.10 : 0.05;
    if (!st_.air && st_.offSupportSeconds > suspension) {
        st_.jump.reset();
        st_.air = true;
        st_.striding = false;
        st_.fallVelocity = st_.driveVelocity;
    }
    impact_ = 0;
    if (st_.air && st_.noGripSeconds <= 0 && held()) {
        // The leg springs absorb the speed into the surface.
        st_.air = false;
        impact_ = std::max(0.0, -math::dot(st_.fallVelocity, up0_));
        if (st_.jump) {
            // A running landing resumes the stride with its remaining horizontal momentum.
            st_.jump.reset();
            st_.driveVelocity = {st_.fallVelocity.x, 0};
            checkGround();
            updateGait();
            return;
        }
        // In a fall the feet caught wherever they met the level. Limit the
        // speed along it to catchSpeed or the legs reach their limit and let go again.
        const double k = math::dot(st_.fallVelocity, up0_);
        st_.driveVelocity = {st_.fallVelocity.x - up0_.x * k, st_.fallVelocity.y - up0_.y * k};
        st_.fitVelocity = {0, 0};
        // Its way along the body is taken again from the steering, but kept where that points across
        // it: held on again down a wall's face with "right" held, taken anew it drove the body off the
        // wall.
        if (st_.latch.value_or(0) == 0 ||
            (steerLength_ != 0 && std::abs(math::dot(steer_, forward0_)) >= drive_.latch)) {
            st_.latch.reset();
        }
        const double vl = std::hypot(st_.driveVelocity.x, st_.driveVelocity.y);
        const double vm = std::min(speed_, drive_.catchSpeed * std::sqrt(rig_.size));
        if (vl > vm) {
            st_.driveVelocity = {st_.driveVelocity.x * vm / vl, st_.driveVelocity.y * vm / vl};
        }
    }
}

// The body's centre as the legs see it: with the height's spring less the touchdowns' dip along its up,
// the sway and the inertia's shift along its forward, the sway in depth.
Vec3 Stepper::legPosition(Vec2 centre, double roll) const {
    const BodyFrame f = bodyFrame(roll);
    const double x = st_.swayAlong.x + st_.inertia.x;
    const double h = st_.height.x - st_.bob;
    return {centre.x + f.up.x * h + f.forward.x * x, centre.y + f.up.y * h + f.forward.y * x,
            st_.swayDepth.x};
}

// The share of a move the body makes before fewer than `keep` legs reach their footholds - a little
// short of where a leg lets go: the body stops first.
double Stepper::reachShare(Vec2 move) const {
    const bool transfer = drive_.adaptiveGait && swinging() == 2;
    const double dd = math::dot(move, move);
    if (dd <= 1e-12) {
        return 1;
    }
    const Vec3 pos0 = legPosition(st_.centre, st_.roll.x);
    const Quat R0 = bodyRotation(st_.roll.x);
    const double Rm = (transfer ? 0.95 : 0.92) * legLength(rig_);
    std::array<double, legCount> shares{};
    std::size_t count = 0;
    for (std::size_t i = 0; i < legCount; ++i) {
        const FootState& F = st_.feet[i];
        if (F.mode != FootMode::Stance) {
            continue;
        }
        const Vec3 h = toWorld(pos0, R0, rig_.legs[i].hip);
        const Vec3 e = h - ankleOver(F.position, F.ankleNormal);
        const double ed = e.x * move.x + e.y * move.y;
        const double e2 = math::dot(e, e);
        if (e2 >= Rm * Rm) {
            shares[count++] = ed > 0 ? 0 : 1;
        } else {
            shares[count++] =
                std::min(1.0, (-ed + std::sqrt(std::max(0.0, ed * ed - dd * (e2 - Rm * Rm)))) / dd);
        }
    }
    // The largest first (an insertion sort of four at most).
    for (std::size_t a = 1; a < count; ++a) {
        for (std::size_t b = a; b > 0 && shares[b] > shares[b - 1]; --b) {
            std::swap(shares[b], shares[b - 1]);
        }
    }
    const std::size_t keep = static_cast<std::size_t>(std::max(1, drive_.keep));
    return count >= keep ? shares[keep - 1] : 1;
}

void Stepper::moveBody() {
    if (st_.air) {
        fall();
    } else if (st_.striding) {
        runOnGround();
    } else {
        walk();
    }
}

// Falling: the game's gravity, a little steering, turning upright; its case out of the level.
void Stepper::fall() {
    const double maxFall = inp_.maxFallSpeed != 0 ? inp_.maxFallSpeed : 1e9;
    st_.fallVelocity.y = std::min(maxFall, st_.fallVelocity.y + inp_.gravity * dt_);
    if (steerLength_ != 0) {
        st_.fallVelocity.x = math::clamp(st_.fallVelocity.x + steer_.x * accel_ * 0.3 * dt_, -speed_, speed_);
    }
    if (st_.jump && st_.fallVelocity.y < 0) {
        // The knees rise above the case as the claws tuck. Sweep their upper
        // reach from each hip, including the projection of the far legs.
        const double reach = (rig_.coxaCm + rig_.femurCm + rig_.radii.knee) * unitsPerCm *
                             std::hypot(1., inp_.projection.shearY);
        const double speed = math::length(st_.fallVelocity);
        const Vec2 direction = st_.fallVelocity * (1 / speed);
        for (const auto& leg : st_.pose.legs) {
            const Vec2 top{inp_.projection.project(leg.knee).x, inp_.projection.project(leg.hip).y - reach};
            if (collision::rayDistance(solid_, top, direction, speed * dt_)) {
                st_.fallVelocity.y = 0;
                break;
            }
        }
    }
    // In sub-steps of half a unit at most, so that the case does not pass through the level.
    const int n = std::max(
        1, static_cast<int>(std::ceil(std::hypot(st_.fallVelocity.x, st_.fallVelocity.y) * dt_ / 0.5)));
    const CaseResponse response{
        {&st_.driveVelocity, &st_.fallVelocity, &st_.fitVelocity}, &st_.contacts, &st_.resting};
    for (int k = 0; k < n; ++k) {
        st_.centre.x += st_.fallVelocity.x * dt_ / n;
        st_.centre.y += st_.fallVelocity.y * dt_ / n;
        pushCaseOut(rig_, solid_, st_.centre, st_.roll.x, response);
    }
    // A low ceiling can cut the ascent short. The feet may catch on the way down.
    if (st_.jump && st_.fallVelocity.y >= 0) {
        st_.noGripSeconds = 0;
    }
    st_.rollTarget += math::wrapPi(-st_.rollTarget);
    st_.driveVelocity = {0, 0};
    st_.fitVelocity = {0, 0};
    st_.raiseSpeed = 0;
    st_.stallSeconds = 0;
}

// Walking: the drive, no further than `keep` legs still reach their footholds - over no footing ahead
// (an edge, the air) the body stops over its last support, the feet ahead reaching for some.
void Stepper::walk() {
    const Vec2 before = st_.centre;
    double horizon = 1;
    // While two claws bridge a gap, share the remaining reach over the time
    // to the next touchdown. This avoids hitting full extension and stopping
    // abruptly for the last few frames before the new support arrives.
    const bool transfer = drive_.adaptiveGait && swinging() == 2;
    if (transfer && dt_ > 0) {
        double remaining = gp_.swingSeconds;
        for (const auto& foot : st_.feet) {
            if (foot.mode == FootMode::Swing) {
                remaining = std::min(remaining, (1 - foot.swingProgress) * foot.swingSeconds);
            }
        }
        horizon = 1 + remaining / dt_;
    }
    Vec2 d{st_.driveVelocity.x * dt_, st_.driveVelocity.y * dt_};
    {
        const double s = reachShare(d * horizon);
        d = {d.x * s, d.y * s};
        if (dt_ > 0 && s < 1) {
            st_.driveVelocity.x *= std::max(s, 0.9);
            st_.driveVelocity.y *= std::max(s, 0.9);
            // Slowing for a future transfer is not a blocked step.
            st_.clipped = s * horizon < 0.5;
        }
    }
    st_.centre.x += d.x;
    st_.centre.y += d.y;

    // Its place and roll: the legs' neutral stance fitted onto the feet's support (Kabsch 1976, in 2D) -
    // a standing foot's place, a swinging one's moving from the one left to the one reached as it goes.
    // So the body turns onto a wall as its front feet step onto it, and spans a chimney with its feet
    // on both walls. Its roll follows; its place follows along the fitted up only (the drive moves it
    // along its way), through a critically damped spring.
    std::array<Vec2, legCount> source;
    std::array<Vec2, legCount> destination;
    std::array<double, legCount> weight;
    std::size_t count = 0;
    double wSum = 0;
    double nx = 0;
    double ny = 0;
    for (std::size_t i = 0; i < legCount; ++i) {
        FootState& F = st_.feet[i];
        F.supportWeight +=
            ((F.mode == FootMode::Air ? 0 : 1) - F.supportWeight) * (1 - std::exp(-dt_ / 0.08));
        if (F.mode == FootMode::Stance) {
            F.hasSupport = true;
            F.supportPoint = {F.position.x, F.position.y};
            F.supportNormal = F.surfaceNormal;
        } else if (F.mode == FootMode::Swing) {
            const double u = carryAt(F.swingProgress);
            F.hasSupport = true;
            F.supportPoint = {math::lerp(F.swingFrom.x, F.swingTo.x, u),
                              math::lerp(F.swingFrom.y, F.swingTo.y, u)};
            const double a = std::atan2(F.normalFrom.y, F.normalFrom.x) + F.turnRad.value_or(0) * u;
            F.supportNormal = {std::cos(a), std::sin(a)};
        }
        if (!F.hasSupport) {
            continue;
        }
        const Vec3 m = rig_.legs[i].neutral;
        source[count] = {m.x * unitsPerCm, -m.y * unitsPerCm};
        destination[count] = F.supportPoint;
        weight[count] = F.supportWeight;
        ++count;
        wSum += F.supportWeight;
        nx += F.supportWeight * F.supportNormal.x;
        ny += F.supportWeight * F.supportNormal.y;
    }
    const std::optional<math::RigidFit2> fit =
        wSum > 1.5
            ? math::fitRigid2({source.data(), count}, {destination.data(), count}, {weight.data(), count})
            : std::nullopt;
    if (fit) {
        const FittedPose fp = fitPose(rig_, *fit, {nx / wSum, ny / wSum}, st_.rollTarget, st_.centre);
        st_.rollTarget = fp.rollRad;
        Vec2 corr = fp.correction;
        // Raised over an edge: by what its place needs now and where it will be in `raiseSeconds`, at a
        // rate of `raiseRate` per unit still to rise, through a first-order filter. Apart from the fit's
        // spring, which takes nothing along the way it goes: its belly on a step's corner, sliding down
        // along it, the rise was taken out with that and it stuck.
        double eR = 0;
        {
            const double em = drive_.raise * rig_.rideHeightCm * unitsPerCm;
            const Vec2 p0{st_.centre.x + corr.x, st_.centre.y + corr.y};
            for (const double tt : {0.0, drive_.raiseSeconds}) {
                const std::optional<double> r =
                    clearUp(rig_, solid_, {p0.x + st_.driveVelocity.x * tt, p0.y + st_.driveVelocity.y * tt},
                            st_.rollTarget, em);
                if (r && *r != 0) {
                    eR = std::max(eR, *r);
                }
            }
        }
        if (groundSpeed_ > 1) {
            const Vec2 u{st_.driveVelocity.x / groundSpeed_, st_.driveVelocity.y / groundSpeed_};
            const double k = math::dot(corr, u);
            const double kv = math::dot(st_.fitVelocity, u);
            corr = {corr.x - u.x * k, corr.y - u.y * k};
            st_.fitVelocity = {st_.fitVelocity.x - u.x * kv, st_.fitVelocity.y - u.y * kv};
        }
        const double W = drive_.fitOmega * springRate_;
        st_.fitVelocity.x += (W * W * corr.x - 2 * W * st_.fitVelocity.x) * dt_;
        st_.fitVelocity.y += (W * W * corr.y - 2 * W * st_.fitVelocity.y) * dt_;
        st_.centre.x += st_.fitVelocity.x * dt_;
        st_.centre.y += st_.fitVelocity.y * dt_;
        // The rise too goes no further than the legs reach: up a pillar under a slab it pushed the body
        // off the pillar, out of its feet's reach.
        const Vec2 nf = bodyFrame(st_.rollTarget).up;
        st_.raiseSpeed = st_.raiseSpeed + (drive_.raiseRate * eR - st_.raiseSpeed) *
                                              (1 - std::exp(-dt_ / drive_.raiseTauSeconds));
        const double sr = reachShare(nf * (st_.raiseSpeed * dt_ * horizon));
        st_.raiseSpeed *= sr;
        st_.centre.x += nf.x * st_.raiseSpeed * dt_;
        st_.centre.y += nf.y * st_.raiseSpeed * dt_;
    } else {
        st_.raiseSpeed = 0;
    }
    // The correction from the contacts steers the drive around a corner.
    // Count that rise as part of the travel for this tick, otherwise the
    // case speeds up as the feet pull it over a lip.
    if (drive_.adaptiveGait && moving_ && steerLength_ > 0) {
        const Vec2 travel = st_.centre - before;
        const double step = math::length(travel);
        const double budget = groundSpeed_ * dt_;
        if (step > budget) {
            st_.centre = before + travel * (budget / step);
        } else if (math::dot(d, travel) > 0) {
            const Vec2 extra = travel * ((budget - step) / step);
            st_.centre = st_.centre + extra * reachShare(extra * horizon);
        }
    }
    pushCaseOut(rig_, solid_, st_.centre, st_.roll.x,
                {{&st_.driveVelocity, &st_.fallVelocity, &st_.fitVelocity}, &st_.contacts, &st_.resting});
    if (hasWay_) {
        way_.off = std::hypot(st_.centre.x - way_.start.x, st_.centre.y - way_.start.y);
    }
    if (dt_ > 0) {
        const double limit = driveSpeedLimit_ != 0 ? driveSpeedLimit_ : speed_;
        const bool held = steerLength_ != 0 && st_.wantDirection &&
                          math::dot({st_.centre.x - before.x, st_.centre.y - before.y}, *st_.wantDirection) <
                              0.25 * limit * dt_;
        st_.stallSeconds = held ? st_.stallSeconds + dt_ : 0;
    }
}

// The body's springs: sagging along its up as legs leave the surface (heavier, more), caught on holding
// on, its roll nodding with the acceleration; the way it faces.
void Stepper::settleBody() {
    double nLoad = 0;
    for (const FootState& F : st_.feet) {
        if (F.mode == FootMode::Stance) {
            nLoad += 1;
        } else if (F.mode == FootMode::Swing) {
            nLoad += 1 - math::smoothstep(F.swingProgress / 0.15) *
                             (1 - math::smoothstep((F.swingProgress - 0.85) / 0.15));
        }
    }
    const double sag = st_.air ? 0
                               : body_.sagCm * rig_.size * (rig_.massKg / body_.referenceMassKg) *
                                     (4 / std::max(1.5, nLoad) - 1);

    // The legs as springs loaded in turn: each touchdown a dip of the body, down and up again over half
    // the stance (minimum jerk), deeper the faster it came down (the spring-mass leg, Blickhan 1989),
    // and at the leg's end of the body, its roll rocking. Not through the body's own springs: at 2.5 Hz
    // they kept little of the crawl's 7 Hz touchdowns. The dip lasts half the stance as it was at the
    // touchdown: by the present stance it hurried as the body braked.
    double dip = 0;
    double dipRoll = 0;
    for (std::size_t i = 0; i < legCount; ++i) {
        const FootState& F = st_.feet[i];
        if (!F.touchdownSeconds) {
            continue;
        }
        const double u = (st_.timeSeconds - *F.touchdownSeconds) / F.touchdownSpan;
        if (u <= 0 || u >= 1) {
            continue;
        }
        const double p = math::hump(u, body_.bobRise, 1 - body_.bobRise) *
                         std::min(F.touchdownSpeed / unitsPerMetre, body_.bobMaxMps);
        dip += p;
        dipRoll -= rig_.legs[i].forward * p;
    }
    // Saturated smoothly (cut at the maximum, two feet down at once kinked the dip), and by the weight
    // on the legs: all of it on a floor, half on a wall, none hanging from a ceiling, where the legs pull.
    const double wG = 0.5 + 0.5 * std::cos(st_.roll.x);
    st_.bob =
        wG * body_.bobCmPerMps * body_.bobMaxMps * std::tanh(dip / body_.bobMaxMps) * rig_.size * unitsPerCm;
    st_.bobRollRad =
        wG * body_.bobRollDegPerMps * body_.bobMaxMps * std::tanh(dipRoll / body_.bobMaxMps) * degToRad;

    // The hind push rocks the nose up, the fore pair catches the body and compresses.
    // Carry the case up through suspension instead of adding four overlapping dips.
    if (gp_.gallopBlend > 0) {
        const double angle = 2 * std::numbers::pi * (st_.phase - 0.12);
        const double rise = 0.055 * rig_.rideHeightCm * unitsPerCm;
        st_.bob = math::lerp(st_.bob, rise * std::cos(angle), gp_.gallopBlend);
        const double rock = -st_.direction * body_.leanDeg * degToRad * std::sin(angle);
        st_.bobRollRad = math::lerp(st_.bobRollRad, rock, gp_.gallopBlend);
    }

    // Lower and leaning into its way at speed, where the way goes on straight; crouched before the way
    // rises ahead (anticipation).
    const double kA = 1 - std::exp(-dt_ / body_.anticipationTauSeconds);
    st_.postureBlend = st_.postureBlend + (posture_ - st_.postureBlend) * kA;
    const double post =
        st_.air ? 0
                : st_.postureBlend * math::smoothstep((groundSpeed_ / unitsPerMetre - body_.postureFromMps) /
                                                      (body_.postureToMps - body_.postureFromMps));
    st_.anticipation = st_.anticipation + ((st_.air ? 0 : anticipation_) - st_.anticipation) * kA;
    const double down = (body_.crouchCm * post + st_.anticipation) * rig_.size * unitsPerCm;

    // Held on after a fall: caught at the speed of the same drop under real gravity.
    if (impact_ > 0) {
        const double gameGravity = inp_.gravity != 0 ? inp_.gravity : 2200;
        st_.height.v -= impact_ * std::sqrt(earthGravity * unitsPerMetre /
                                            std::max(earthGravity * unitsPerMetre, gameGravity));
    }
    st_.height = math::springStep(st_.height, -sag * unitsPerCm - down, body_.omega * springRate_,
                                  st_.air ? 0.9 : body_.zeta, dt_);
    if (st_.jump) {
        // Squat over the last stride. Bring the nose up as the forelegs unload,
        // leaving the hind pair to finish the stroke before the legs fold.
        const double t = st_.jump->seconds;
        const double load = math::smoothstep((t + State::Jump::gatherSeconds) / State::Jump::crouchSeconds);
        const double stroke = State::Jump::gatherSeconds - State::Jump::crouchSeconds;
        const double push = math::clamp(1 + t / stroke, 0., 1.);
        const double squat = std::max(0., rig_.rideHeightCm - rig_.bodyHeightCm) * unitsPerCm;
        st_.bob = math::lerp(st_.bob, st_.height.x + squat, load * (1 - push * push));
        const double tilt = math::smoothstep((t + stroke) / (stroke + 0.04));
        const double pitch = math::lerp(-6., 18., tilt) * degToRad * sign(st_.jump->run);
        st_.bobRollRad = math::lerp(st_.bobRollRad, pitch, load * (1 - math::smoothstep((t - 0.05) / 0.15)));
    }
    // The nod and the shift by the steering's acceleration, saturated smoothly (cut, they kinked as the
    // body braked).
    const double nod = st_.air
                           ? 0
                           : (8 * std::tanh(body_.nodDegPerMps2 * st_.keyAcceleration / unitsPerMetre / 8) -
                              st_.direction * body_.leanDeg * post) *
                                 degToRad;
    st_.roll = math::springStep(st_.roll, st_.rollTarget + nod, body_.rollOmega * springRate_, 0.75, dt_);
    {
        const double im = body_.inertMaxCm * rig_.size * unitsPerCm;
        const double target = st_.air ? 0
                                      : im * std::tanh(-body_.inertCmPerMps2 * rig_.size * unitsPerCm *
                                                       st_.keyAcceleration / unitsPerMetre / im);
        st_.inertia =
            math::springStep(st_.inertia, target, body_.inertOmega * springRate_, body_.inertZeta, dt_);
    }
    // The way it faces (degrees; through the viewer): the eyes at the body's ends cross-fade by it.
    const double faceTarget = st_.direction < 0 ? -180 : 0;
    st_.facing = math::springStep(st_.facing, faceTarget, body_.faceOmega, 1, dt_);
    if (std::abs(st_.facing.x - faceTarget) < 0.05 && std::abs(st_.facing.v) < 0.5) {
        st_.facing.x = faceTarget;
    }
}

// The clock. Places are as drawn: a foot's contact and its neutral place, along the surface it stands
// on. The body is taken as drawn too: its roll with the touchdowns' rocking.
void Stepper::runClock() {
    drawnRoll_ = st_.roll.x + st_.bobRollRad;
    const BodyFrame frame = bodyFrame(drawnRoll_);
    up_ = frame.up;
    forward_ = frame.forward;
    position_ = legPosition(st_.centre, drawnRoll_);
    rotation_ = bodyRotation(drawnRoll_);
    for (std::size_t i = 0; i < legCount; ++i) {
        neutralDrawn_[i] = inp_.projection.project(toWorld(position_, rotation_, rig_.legs[i].neutral));
        // Each leg's lift-off in the cycle; "leading" are the legs at the end it goes toward.
        const LegRig& leg = rig_.legs[i];
        const bool leading = leg.forward * st_.direction > 0;
        const double walk = (leg.side < 0 ? 0 : 0.5) + (leading ? gp_.lag : 0);
        // Keep the diagonal at phase 1 (= 0) on its own side of the wrap as it separates.
        // On walls and ceilings space the four exchanges evenly so the
        // next claw touches before the previous one releases.
        const bool cling = track_.axis.x != 1;
        const double gallop =
            (leg.side < 0 ? 0 : (cling ? 0.25 : 0.13)) + (leading ? (cling ? 0.5 : 0.43) : 0);
        offsets_[i] = math::lerp(walk, gallop, gp_.gallopBlend);
    }
    tolerance_ = gait_.tolerance * rig_.reachCm * unitsPerCm;
    bool need = false;
    bool anySwing = false;
    for (std::size_t i = 0; i < legCount; ++i) {
        const FootState& F = st_.feet[i];
        errors_[i] = F.mode == FootMode::Stance
                         ? std::abs((F.contact.x - neutralDrawn_[i].x) * -F.surfaceNormal.y +
                                    (F.contact.y - neutralDrawn_[i].y) * F.surfaceNormal.x)
                         : 0;
        need = need || errors_[i] > tolerance_;
        anySwing = anySwing || F.mode == FootMode::Swing;
    }
    need = need || anySwing || (!st_.air && st_.blocked);
    const double rate = st_.air ? 0 : moving_ ? 1 / gp_.cycleSeconds : need ? 1 / gp_.restCycleSeconds : 0;

    // Starting from a stop: the clock is set just before the lift-off of the foot furthest behind where
    // it goes - from standing, a trailing hind foot, as the sequence starts. (Waiting for the offsets,
    // the first foot lifted late, far behind, its leg folded to its limit.)
    const bool pushingOff = st_.striding && moving_ && st_.pose.speed < 0.03 * unitsPerMetre;
    if (rate > 0 && (!st_.running || pushingOff)) {
        const Vec2 u = groundSpeed_ > 1
                           ? Vec2{st_.driveVelocity.x / groundSpeed_, st_.driveVelocity.y / groundSpeed_}
                           : forward_;
        double best = -std::numeric_limits<double>::infinity();
        std::size_t first = 0;
        for (std::size_t i = 0; i < legCount; ++i) {
            const FootState& F = st_.feet[i];
            if (F.mode != FootMode::Stance) {
                continue;
            }
            const LegRig& leg = rig_.legs[i];
            const double score =
                -math::dot({F.contact.x - neutralDrawn_[i].x, F.contact.y - neutralDrawn_[i].y}, u) +
                (leg.forward * st_.direction < 0 ? 0.5 : 0) + (leg.side < 0 ? 0.1 : 0);
            if (score > best) {
                best = score;
                first = i;
            }
        }
        st_.phase = std::floor(st_.phase) + offsets_[first] - 1e-4;
        if (st_.phase < 0) {
            st_.phase += 1;
        }
    }
    st_.running = rate > 0;
    phaseBefore_ = st_.phase;
    st_.phase += rate * dt_;

    // The clockwork's gears: driven by the clock, signed by the way it goes; their speed eased (the
    // clock's rate steps at a start and a stop).
    st_.gearRate += (rate * st_.direction - st_.gearRate) * (1 - std::exp(-dt_ / body_.gearTauSeconds));
    st_.gearTurns += st_.gearRate * dt_;

    // The crawl's sway: toward the feet it stands on, along the body and in depth, each leg unloaded a
    // little before it lifts and until it is down (static stability: McGhee & Frank's support polygon).
    double cx = 0;
    double cz = 0;
    double cw = 0;
    double mx4 = 0;
    double mz4 = 0;
    for (std::size_t i = 0; i < legCount; ++i) {
        const double q = std::fmod(std::fmod(st_.phase - offsets_[i], 1) + 1, 1);
        const double sw = 1 - gp_.dutyFactor;
        const double a = 0.1;
        const double unload = q < sw       ? 1
                              : q < sw + a ? 1 - math::smoothstep((q - sw) / a)
                              : q > 1 - a  ? math::smoothstep((q - 1 + a) / a)
                                           : 0;
        const FootState& F = st_.feet[i];
        const double w = 1 - unload;
        const double u = math::dot(inp_.projection.project(F.position), forward_);
        cx += w * u;
        cz += w * F.position.z;
        cw += w;
        mx4 += u / 4;
        mz4 += F.position.z / 4;
    }
    const double swayK = body_.sway * (1 - gp_.trotBlend) * (rate > 0 ? 1 : 0);
    const double smax = body_.swayMax * rig_.reachCm * unitsPerCm;
    double tx = cw > 0.5 ? (cx / cw - mx4) * swayK : 0;
    double tz = cw > 0.5 ? (cz / cw - mz4) * swayK : 0;
    const double tl = std::hypot(tx, tz);
    if (tl > smax) {
        tx *= smax / tl;
        tz *= smax / tl;
    }
    if (st_.air) {
        tx = 0;
        tz = 0;
    }
    st_.swayAlong = math::springStep(st_.swayAlong, tx, body_.swayOmega * springRate_, 1, dt_);
    st_.swayDepth = math::springStep(st_.swayDepth, tz, body_.swayOmega * springRate_, 1, dt_);

    position_ = legPosition(st_.centre, drawnRoll_);
    for (std::size_t i = 0; i < legCount; ++i) {
        hips_[i] = toWorld(position_, rotation_, rig_.legs[i].hip);
    }
    // The body's velocity: a foot meeting the level in the air stands only if its leg will still reach
    // it a moment on.
    bodyVelocity_ = dt_ > 0 && st_.lastPosition ? (position_ - *st_.lastPosition) * (1 / dt_) : Vec3{0, 0, 0};
    st_.lastPosition = position_;
}

} // namespace prkos::crawler::detail
