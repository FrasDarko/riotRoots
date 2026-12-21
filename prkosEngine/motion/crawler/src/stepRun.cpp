// Running on continuous ground. The case and the claws still use the level's profile.
// The legs can now take a full swing even when a stance lasts only a few ticks.
#include "hull.hpp"
#include "stepper.hpp"

#include "prkos/collision/surface.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/math/spring.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::crawler::detail {

Vec2 Stepper::groundAt(double along) const {
    return ground_ + tangent_ * (advance_ + along);
}

double Stepper::Track::height(double x) const {
    const double offset = math::clamp((x - origin) * direction / spacing, first, last);
    const int i = static_cast<int>(std::floor(offset));
    return math::lerp(sample(i), sample(std::min(last, i + 1)), offset - i);
}

double Stepper::Track::grade(double x, double halfSpan) const {
    return (height(x + halfSpan) - height(x - halfSpan)) / (2 * halfSpan);
}

// Follow the connected surface in both directions. A stair riser, wall, hole or
// low overhang ends the strip. Use the same grid from tick to tick so that a
// rasterised incline does not appear to change as the case advances.
void Stepper::traceGround(double span, double ride, double look) {
    auto& t = track_;
    constexpr double dx = Track::spacing;
    // Only the direction of sampling changes as the case turns. The
    // surface normal and the travel direction come from the samples.
    t.down = {-t.axis.y, t.axis.x};
    const Vec2 c = t.local(st_.centre);
    const Vec2 up = t.down * -1;
    t.origin = std::round(c.x / dx) * dx;
    const auto middle = collision::surfaceOnLine(solid_, t.world({t.origin, c.y + ride}), up, ride, 2 * ride);
    if (!middle) {
        return;
    }
    t.y[Track::rear] = t.local(*middle).y;
    const double steep = inp_.clingDeg < 48 ? std::tan(inp_.clingDeg * degToRad) : 1.15;
    const auto occupied = [&](double x, double y) {
        const Vec2 p = t.world({x, y});
        return solid_(p.x, p.y);
    };
    for (const int side : {-1, 1}) {
        const double length = side < 0 ? 1.8 * span + dx : look;
        const int steps =
            std::min(side < 0 ? Track::rear : Track::front, static_cast<int>(std::ceil(length / dx)));
        for (int j = 1; j <= steps; ++j) {
            const int i = j * side;
            const double x = t.origin + t.direction * i * dx;
            const double y = t.sample(i - side);
            const auto h = collision::surfaceOnLine(solid_, t.world({x, y}), up, 3, 3);
            if (!h) {
                break;
            }
            const double level = t.local(*h).y;
            if (std::abs(level - y) > dx * steep + 0.55 || occupied(x, level - ride) ||
                occupied(x, level - ride - 0.5 * rig_.bodyHeightCm * unitsPerCm)) {
                break;
            }
            t.y[static_cast<std::size_t>(Track::rear + i)] = level;
            if (side > 0) {
                t.last = i;
            } else {
                t.first = i;
            }
        }
    }
}

// Normal acceleration is speed squared times curvature. Estimate the
// turn over a working leg span, allowing for the level's raster. Add the
// available braking distance before the leading pair reaches that turn.
double Stepper::paceLimit(double span, double clear, double requested, double decel) {
    const double x = track_.local(st_.centre).x;
    double limit = requested;
    const auto ahead = [&](double distance, double target) {
        const double room = std::max(0., distance - 0.9 * span);
        limit = std::min(limit, std::sqrt(target * target + 2 * decel * room));
    };
    const auto& t = track_;
    constexpr double dx = Track::spacing;
    const int radius = std::max(2, static_cast<int>(std::round(0.75 * span / dx)));
    for (int i = t.first + radius; i + radius <= t.last; ++i) {
        const double distance = (t.origin - x) * t.direction + i * dx;
        const double s0 = (t.sample(i) - t.sample(i - radius)) / (radius * dx);
        const double s1 = (t.sample(i + radius) - t.sample(i)) / (radius * dx);
        const double change = std::abs(std::atan(s1) - std::atan(s0));
        const double arc = 0.5 * radius * dx * (std::hypot(1., s0) + std::hypot(1., s1));
        const double turn = change - 1.0 / arc;
        if (turn > 0) {
            const double cap = std::sqrt(decel * arc / turn);
            ahead(std::abs(distance), std::max(transferSpeed_, cap));
        }
        const double weight = 1 - math::smoothstep((std::abs(distance) / span - 0.3) / 1.2);
        bend_ = std::max(bend_, weight * math::smoothstep((change - 0.08) / 0.85));
    }
    // Land the last running pair a little closer to the hips, leaving
    // room to turn while the opposite legs find the new face.
    bend_ = std::max(bend_, 0.5 * math::smoothstep((3 * span - clear) / (1.5 * span)));
    if (t.last < Track::front) {
        ahead(clear - 0.9 * span, transferSpeed_);
    }
    return limit;
}

// Fit the case over the footprint. Its direction is the average grade and
// its pitch starts following the next grade before the feet cross the break.
void Stepper::fitGround(double span, double ride) {
    const double x = track_.local(st_.centre).x;
    const double grade = track_.grade(x, span);
    tangent_ = track_.world(normalized2({1, grade}));
    double sum = 0;
    for (int i = -4; i <= 4; ++i) {
        sum += track_.height(x + span * i / 4);
    }
    const double crest =
        0.25 * (track_.height(x - span * 0.32) + 2 * track_.height(x) + track_.height(x + span * 0.32));
    const double floor = std::min(sum / 9, crest + 0.02 * ride);
    ground_ = track_.world({x, floor});
    ground_ = ground_ + tangent_ * math::dot(st_.centre - ground_, tangent_);
    const double preview = math::clamp(0.085 * track_.local(st_.driveVelocity).x, -0.75 * span, 0.75 * span);
    const double slope = track_.grade(x + preview, 0.95 * span);
    rollAhead_ = std::atan2(-track_.axis.y, track_.axis.x) - std::atan(slope);
}

void Stepper::checkGround() {
    const bool wasRunning = st_.striding;
    st_.striding = false;
    if (!drive_.adaptiveGait || st_.air || (!wasRunning && steerLength_ == 0)) {
        return;
    }
    // With only two supporting feet, their step has to last through
    // the opposite pair's swing. The rig and driver set both quantities.
    const double step = inp_.stepShare > 0 ? inp_.stepShare * rig_.reachCm : rig_.stepMaxCm;
    const double swing = gaitParams(rig_, 0, gaitOptions_).swingSeconds;
    transferSpeed_ = step * unitsPerCm / swing;
    const double requested = speed_;
    speed_ = std::min(requested, transferSpeed_);
    const int latch = st_.latch.value_or(0);
    if ((steerLength_ == 0 && !st_.running && math::length(st_.driveVelocity) < 1) ||
        st_.contacts.count > 0 || (steerLength_ > 0 && !latch) ||
        (!wasRunning && (standing() < 2 || !latch))) {
        return;
    }
    for (const auto& foot : st_.feet) {
        if (foot.mode == FootMode::Air) {
            return;
        }
    }
    const double ride = rig_.rideHeightCm * unitsPerCm;
    const double span = rig_.widthCm * 0.5 * unitsPerCm;
    if (ride <= 0 || span <= 0) {
        return;
    }
    const double v = math::length(st_.driveVelocity);
    // Keep the preview independent of the walk button. Releasing it restores
    // the driver's own acceleration curve where the route is clear.
    const double approach = std::max({requested, v, inp_.profile ? inp_.profile->maximum : 0.0});
    const double direction =
        v > transferSpeed_ || !latch ? sign(math::dot(st_.driveVelocity, forward0_)) : latch;
    track_.direction = direction == 0 ? 1 : direction;
    const double lead = 1.4 * span + 1;
    // Even a very slow launch setting must allow full speed on a long
    // straight. Use enough braking to stop inside the visible strip.
    const double visible = std::max(Track::spacing, Track::front * Track::spacing - 2.65 * span);
    const double decel = std::max(0.35 * accel_, approach * approach / (2 * visible));
    const double stop = approach * approach / (2 * std::max(1., decel));
    const double look = 2.65 * span + stop;
    // Pitch includes a spring and the nod under braking. Keep sampling
    // along the previous surface tangent while running.
    const Vec2 heading = wasRunning && v > 1
                             ? st_.driveVelocity * (sign(math::dot(st_.driveVelocity, forward0_)) / v)
                             : forward0_;
    const Vec2 horizontal{sign(heading.x), 0};
    const Vec2 vertical{0, sign(heading.y)};
    const bool tall = std::abs(heading.y) > 0.76;
    const auto sample = [&](Vec2 axis) {
        track_.axis = axis;
        track_.first = track_.last = 0;
        traceGround(span, ride, look);
        const double centre = (track_.local(st_.centre).x - track_.origin) * track_.direction;
        const double clear = track_.last * Track::spacing - centre;
        return clear >= lead + (wasRunning ? 0 : 0.6 * span) &&
               centre - track_.first * Track::spacing >= lead;
    };
    // A diagonal can continue into either grid. At a join the rear
    // feet may still be on the steeper face. Retain the connected strip.
    if (!sample(tall ? vertical : horizontal) &&
        (std::min(std::abs(heading.x), std::abs(heading.y)) < 0.5 || !sample(tall ? horizontal : vertical))) {
        return;
    }
    const double x = track_.local(st_.centre).x;
    const double clear = track_.last * Track::spacing - (x - track_.origin) * track_.direction;
    fitGround(span, ride);
    if (tangent_.x < std::cos(inp_.clingDeg * degToRad) || math::dot(tangent_, forward0_) < 0.93 ||
        (!wasRunning && std::abs(math::length(st_.centre - ground_) - ride) > ride * 0.2)) {
        return;
    }
    const double limit = paceLimit(span, clear, approach, decel);
    // Round the changes of acceleration over part of a swing. On clear
    // ground the controller can then follow its full acceleration curve.
    if (!wasRunning) {
        st_.terrainSpeed = v > 0 ? v : limit;
    }
    const double rate = swing * (limit < st_.terrainSpeed ? 0.2 : 0.35);
    const double change = (limit - st_.terrainSpeed) * (1 - std::exp(-dt_ / rate));
    // The leg exchange can release the previous constraint in a swing.
    // The driver's own acceleration still determines how soon it gets there.
    const double recovery = std::max(0.5 * accel_, transferSpeed_ / swing);
    st_.terrainSpeed += math::clamp(change, -std::max(0.5 * accel_, decel) * dt_, recovery * dt_);
    if (st_.terrainSpeed < requested - 0.01 || limit < requested) {
        groundLimit_ = st_.terrainSpeed;
        speed_ = std::min(requested, *groundLimit_);
    } else {
        speed_ = requested;
    }
    st_.striding = true;
    gaitOptions_.openGround = true;
    hasWay_ = true;
    way_.count = 2;
    way_.points[0] = ghost(st_.centre, st_.roll.x);
    const double end = x + track_.direction * clear;
    way_.points[1] = ghost(track_.world({end, track_.height(end) - ride}),
                           std::atan2(-track_.axis.y, track_.axis.x) -
                               std::atan(track_.grade(end - 0.5 * track_.direction * span, 0.5 * span)));
    way_.points[1].along = clear;
}

void Stepper::runOnGround() {
    const Vec2 normal{tangent_.y, -tangent_.x};
    advance_ = math::dot(st_.driveVelocity, tangent_) * dt_;
    const double h = math::dot(st_.centre - ground_, normal);
    const auto height =
        math::springStep({h, math::dot(st_.fitVelocity, normal)}, rig_.rideHeightCm * unitsPerCm,
                         1.8 * drive_.fitOmega * springRate_, 1, dt_);
    const double rise = height.x - h;
    const double distance = std::hypot(advance_, rise);
    const double share = moving_ && steerLength_ > 0 && distance > 0 ? std::abs(advance_) / distance : 1;
    advance_ *= share;
    st_.centre = st_.centre + tangent_ * advance_ + normal * (rise * share);
    st_.fitVelocity = normal * height.v;
    st_.rollTarget += math::wrapPi(rollAhead_ - st_.rollTarget);
    st_.stallSeconds = 0;
    st_.raiseSpeed = 0;
    pushCaseOut(rig_, solid_, st_.centre, st_.roll.x,
                {{&st_.driveVelocity, &st_.fallVelocity, &st_.fitVelocity}, &st_.contacts, &st_.resting});
}

// Projection shifts each foot along the surface as well as across it.
// Compensate along the tangent and leave room for the farther-reaching
// pair to finish a full stance, even when the case is upside down.
double Stepper::strideOffset(std::size_t i) const {
    const auto& leg = rig_.legs[i];
    const Vec2 shear = {-inp_.projection.shearX, inp_.projection.shearY};
    const Vec2 lift = shear * legDepth_[i];
    const double depth = math::dot(lift, Vec2{-tangent_.y, tangent_.x});
    const double shift = math::dot(lift, tangent_);
    const double room = std::abs(shift) * gp_.trotBlend;
    const double reach =
        leg.neutral.x * unitsPerCm - (0.42 * depth * gp_.trotBlend + 0.65 * room) * leg.forward;
    return reach * (1 - 0.48 * bend_) - shift;
}

void Stepper::strideFeet() {
    foldRadius_ = foldRadius(rig_) + 10 * rig_.size * unitsPerCm;
    depthWay_ = math::normalized(Vec3{-inp_.projection.shearX, inp_.projection.shearY, 1});
    const Vec2 normal{tangent_.y, -tangent_.x};
    const auto& t = track_;
    const Vec2 up = t.down * -1;
    const double speed = math::dot(st_.driveVelocity, tangent_);
    const double half = 0.5 * speed * std::min(gp_.stanceSeconds, 0.30) * (1 - 0.4 * bend_);
    // At a change of gait choose the first incoming foot before releasing the last
    // support. A hurried step can bring that touchdown forward a little.
    FootState* nextFoot = nullptr;
    double untilContact = 1;
    for (auto& f : st_.feet) {
        const double left = (1 - f.swingProgress) * f.swingSeconds;
        if (f.mode == FootMode::Swing && left < untilContact) {
            nextFoot = &f;
            untilContact = left;
        }
    }
    // On a restart the stride clock can be ahead of the feet. Predict
    // when the last planted leg will run out of reach, and bring the next
    // touchdown forward before the knee is forced straight. Do this before
    // advancing any swing so all legs get the same notice.
    if (t.axis.x != 1 && moving_ && standing() == 1 && nextFoot && nextFoot->stride) {
        const Vec2 along = tangent_ * sign(speed);
        for (std::size_t i = 0; i < legCount; ++i) {
            const auto& foot = st_.feet[i];
            if (foot.mode != FootMode::Stance) {
                continue;
            }
            const double left = std::max(dt_, reachMargin(i, along) / groundSpeed_ - dt_);
            auto& rate = nextFoot->stride->rate;
            rate = math::clamp(untilContact / left, rate, 2.0);
        }
    }
    for (std::size_t i = 0; i < legCount; ++i) {
        FootState& f = st_.feet[i];
        const double base = strideOffset(i);
        const double offset =
            t.local(inp_.projection.project(f.position) - groundAt(base)).x / t.local(tangent_).x;
        const double q = st_.phase - offsets_[i];
        const double phase = q - std::floor(q);
        const bool due = std::floor(phaseBefore_ - offsets_[i]) < std::floor(q);
        if (f.mode == FootMode::Stance) {
            const Vec3 point = inp_.projection.lift(f.contact, legDepth_[i]);
            f.position = point + outOfFold(i, point, f.ankleNormal);
            const bool late = -(offset - advance_) * st_.direction > 0.56 * rig_.reachCm * unitsPerCm;
            const bool settle = !moving_ && std::abs(offset) > tolerance_;
            if (!(due && (moving_ || settle)) && !(late && moving_) &&
                !atLimit(i, f.position, f.ankleNormal, false)) {
                continue;
            }
            // A late lift can shorten a stance, never an entire following one. Keep a
            // supporting foot through a transition until the next touchdown is committed.
            if (gp_.dutyFactor >= 0.5 && standing() <= 2 && !atLimit(i, f.position, f.ankleNormal, true)) {
                continue;
            }
            if (standing() == 1 && t.axis.x != 1) {
                continue;
            }
            if (standing() == 1 && untilContact > 0.04) {
                if (!nextFoot || !nextFoot->stride || !late) {
                    continue;
                }
                nextFoot->stride->rate = math::clamp(untilContact / 0.07, 1.0, 2.0);
            }
            if (!late && moving_ && f.touchdownSeconds &&
                st_.timeSeconds - *f.touchdownSeconds < 0.35 * std::min(0.10, gp_.stanceSeconds)) {
                continue;
            }
        }
        if (f.mode != FootMode::Swing || !f.stride) {
            Vec2 aim = t.local(groundAt(base + speed * gp_.swingSeconds + half));
            aim.y = track_.height(aim.x);
            startSwing(i, gp_.swingSeconds,
                       {false, t.world(aim), normal, legDepth_[i], position_, rotation_});
            f.stride = FootState::Stride{base + offset + advance_, speed, base + half, speed};
            f.swingSeconds = gp_.swingSeconds;
            if (!due && moving_) {
                double remaining = 1 - gp_.dutyFactor - phase;
                if (remaining < 0) {
                    remaining += 1;
                }
                f.swingSeconds = math::clamp(remaining * gp_.cycleSeconds, 0.75 * gp_.swingSeconds,
                                             1.15 * gp_.swingSeconds);
            }
            f.lift = gait_.lift * rig_.kneeHeightCm * unitsPerCm;
        }
        // Hermite in the translating frame. Both ends are stationary in the world.
        // On braking or reversing, the landing follows the signed velocity continuously.
        auto& stride = *f.stride;
        const double next = f.swingProgress + dt_ * stride.rate / f.swingSeconds;
        const double u = next >= 1 - 1e-9 ? 1 : next;
        f.swingProgress = u;
        const double blend = math::smoothstep(u);
        // Keep the planted end of the arc from jumping across neutral on the tick
        // the velocity changes sign. Aim corrections fade as the claws touch.
        const double response = (1 - std::exp(-dt_ / 0.022)) * (1 - math::smoothstep((u - 0.8) / 0.2));
        stride.to = math::lerp(stride.to, base + half, response);
        stride.landSpeed = math::lerp(stride.landSpeed, speed, response);
        const double r = math::lerp(stride.from, stride.to, blend) +
                         u * (1 - u) * f.swingSeconds * (stride.landSpeed * u - stride.liftSpeed * (1 - u));
        const double left = (1 - u) * f.swingSeconds;
        Vec2 target = t.local(groundAt(stride.to + speed * left / stride.rate));
        target.y = track_.height(target.x);
        const auto hit = collision::surfaceOnLine(solid_, t.world(target), up, 2, 2);
        if (hit) {
            target = t.local(*hit);
        }
        f.swingTo = inp_.projection.lift(t.world(target), legDepth_[i]);
        const double grade = track_.grade(target.x, 3);
        f.normalTo = t.world(normalized2({grade, -1}));
        f.turnRad =
            math::wrapPi(std::atan2(f.normalTo.y, f.normalTo.x) - std::atan2(f.normalFrom.y, f.normalFrom.x));
        const double arc = 16 * u * u * (1 - u) * (1 - u);
        Vec2 point = t.local(groundAt(r));
        // Carry the foot along a continuous arc between its supports. At a
        // crest the level can rise above that chord. Raise the arc there and
        // check the actual surface near touchdown, including raster edges.
        const auto start = t.local(inp_.projection.project(f.swingFrom));
        const double floor = track_.height(point.x);
        const double path = math::lerp(start.y, target.y, blend) - *f.lift * arc;
        point.y = std::min(path, floor - 0.8 * (*f.lift) * arc);
        if (point.y > floor - 1.5) {
            const auto surface = collision::surfaceOnLine(solid_, t.world({point.x, floor}), up, 2, 2);
            if (surface) {
                point.y = std::min(point.y, t.local(*surface).y - 0.12);
            }
        }
        f.position = inp_.projection.lift(t.world(point), legDepth_[i]);
        f.position = f.position + outOfFold(i, f.position, f.normalTo);
        if (u >= 1) {
            if (!hit) {
                f.mode = FootMode::Air;
                f.probing = true;
                f.airFromModel = toModel(position_, rotation_, f.position);
                f.airSeconds = 0;
                continue;
            }
            f.position = f.swingTo;
            f.contact = *hit;
            f.position = f.position + outOfFold(i, f.position, f.normalTo);
            f.surfaceNormal = f.normalTo;
            f.mode = FootMode::Stance;
            f.touchdownSeconds = st_.timeSeconds;
            f.touchdownSpeed = groundSpeed_;
            f.touchdownSpan = std::max(0.1, gp_.stanceSeconds);
        }
    }
}

} // namespace prkos::crawler::detail
