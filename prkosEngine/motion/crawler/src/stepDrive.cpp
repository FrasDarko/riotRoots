// The steering, the way ahead and the drive: what the body is asked to do in this step.
#include "hull.hpp"
#include "stepper.hpp"

#include "prkos/collision/surface.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/math/rigidFit.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::crawler::detail {

// The steering (the way pointed on the screen): along the body's surface - its +x end's way or back,
// kept while it is held, round a corner onto a wall or a ceiling - when it points within 67 degrees of
// it; else as it points: away from its surface or toward it (up and down a chimney's shaft).
void Stepper::takeSteering() {
    const double ix = inp_.steerX;
    const double iy = inp_.steerY;
    steerLength_ = std::hypot(ix, iy);
    steer_ = steerLength_ != 0 ? Vec2{ix / steerLength_, iy / steerLength_} : Vec2{0, 0};
    if (!(st_.steer == Vec2{ix, iy})) {
        st_.steer = {ix, iy};
        st_.latch.reset();
    }
    if (steerLength_ != 0 && !st_.latch) {
        const double ct = math::dot(steer_, forward0_);
        st_.latch = std::abs(ct) >= drive_.latch ? static_cast<int>(sign(ct)) : 0;
    }
}

Ghost Stepper::ghost(Vec2 centre, double roll) const {
    const BodyFrame f = bodyFrame(roll);
    return {centre,
            roll,
            {centre.x + f.up.x * st_.height.x, centre.y + f.up.y * st_.height.x, st_.swayDepth.x},
            bodyRotation(roll),
            f.up,
            f.forward,
            0};
}

// How far along its way the body goes in `time` - from v0 toward vWanted at its acceleration, slowing
// at its braking - and how fast it goes then. (Aimed by the wanted speed alone, the feet of a body
// starting at 2 m/s stepped 1.4 m ahead of it.)
Travel Stepper::travel(double v0, double vWanted, double time) const {
    const double dv = vWanted - v0;
    const double a = dv >= 0 ? accel_ : brake_;
    const double tr = std::min(time, std::abs(dv) / std::max(1e-6, a));
    const double as = sign(dv) * a;
    return {v0 * tr + 0.5 * as * tr * tr + vWanted * (time - tr), v0 + as * tr};
}

// Half the stance's travel at a speed, units: the neutral point a foot lands ahead of (Raibert 1986).
double Stepper::halfStance(double speed) const {
    return 0.5 * speed * gaitParams(rig_, speed / unitsPerMetre, gaitOptions_).stanceSeconds;
}

// THE WAY AHEAD: a ghost of the body moved the way the steering drives it (along its body, or as
// pointed) in steps of `stepLength`, its feet on the footholds its legs find there, its roll and its
// place along its up the fit of its stance onto them (without the body's springs), its case out of the
// level. No footing for `keep` legs, or its case holding it: the way ends. It is not a guide - the body
// is where its feet hold it; the drive follows it and slows to a stop at its end, and the feet aim at
// the ghost's stance where the body will be (a model-predictive look ahead: Kalakrishnan et al. 2011,
// Jenelten et al. 2020).
//
// It is as long as the furthest aim asks - where the body will be half a stance after a swing's end -
// and as the body needs to stop, with a look further; with the steering let go, it leads where the
// body stops, the way it goes.
void Stepper::buildWay(double v0, double vWanted, double swingSeconds) {
    const bool steering = steerLength_ != 0;
    const Travel t1 = travel(v0, vWanted, swingSeconds);
    const bool coasting = !steering && v0 > 1e-3;
    const Vec2 coast = coasting ? Vec2{st_.driveVelocity.x / v0, st_.driveVelocity.y / v0} : Vec2{};
    const double vm = std::max(v0, vWanted);
    const double length = std::max(t1.distance + halfStance(t1.speed),
                                   steering ? vm * vm / (2 * brake_) + 2 * wayTuning_.look : 0.0) +
                          wayTuning_.stepLength;

    hasWay_ = true;
    way_.count = 1;
    way_.points[0] = ghost(st_.centre, st_.roll.x);
    way_.end.reset();
    way_.wedged = false;
    way_.off = 0;
    way_.start = st_.centre;
    if (!steering && !coasting) {
        return;
    }

    Vec2 centre = st_.centre;
    double roll = st_.roll.x;
    const int steps = std::min(wayTuning_.steps, static_cast<int>(maxWayPoints) - 1);
    double s = 0;
    for (int k = 0; k < steps && s < length; ++k) {
        const BodyFrame f = bodyFrame(roll);
        const int latch = st_.latch.value_or(0);
        const Vec2 d = coasting     ? coast
                       : latch != 0 ? Vec2{f.forward.x * latch, f.forward.y * latch}
                                    : steer_;
        const double ds = std::min(wayTuning_.stepLength, length - s + 0.05);
        const Vec2 moved{centre.x + d.x * ds, centre.y + d.y * ds};
        const Ghost g = ghost(moved, roll);

        // The ghost's feet: each leg's foothold about its neutral place.
        std::array<Vec2, legCount> source;
        std::array<Vec2, legCount> destination;
        std::array<double, legCount> weight;
        std::size_t found = 0;
        double nx = 0;
        double ny = 0;
        for (std::size_t i = 0; i < legCount; ++i) {
            const LegRig& leg = rig_.legs[i];
            const FootholdQuery query{inp_.projection.project(toWorld(g.position, g.rotation, leg.neutral)),
                                      inp_.projection.project(toWorld(g.position, g.rotation, leg.hip)),
                                      g.up,
                                      legDepth(leg),
                                      {g.forward.x * leg.forward, g.forward.y * leg.forward},
                                      std::nullopt};
            const std::optional<Foothold> fh = findFoothold(rig_, solid_, inp_.clingDeg, query);
            if (!fh) {
                continue;
            }
            const Vec3 q = inp_.projection.lift(fh->point, legDepth_[i]);
            source[found] = {leg.neutral.x * unitsPerCm, -leg.neutral.y * unitsPerCm};
            destination[found] = {q.x, q.y};
            weight[found] = 1;
            ++found;
            nx += fh->normal.x;
            ny += fh->normal.y;
        }
        const std::optional<math::RigidFit2> fit =
            static_cast<int>(found) < drive_.keep
                ? std::nullopt
                : math::fitRigid2({source.data(), found}, {destination.data(), found},
                                  {weight.data(), found});
        if (!fit) {
            way_.end = s;
            break;
        }
        const double count = static_cast<double>(found);
        const FittedPose fp = fitPose(rig_, *fit, {nx / count, ny / count}, roll, moved);
        const Vec2 before = centre;
        // The fit's correction is no more than a step: where the footholds switched from one surface to
        // another (a trapdoor's edge, the ceiling beyond) the ghost jumped to and fro, the way
        // zigzagged, and the body driven along it went off the ceiling.
        {
            const double cc = std::hypot(fp.correction.x, fp.correction.y);
            const double kc = cc > ds ? ds / cc : 1;
            centre = {moved.x + fp.correction.x * kc, moved.y + fp.correction.y * kc};
        }
        roll = fp.rollRad;
        {
            const std::optional<double> e =
                clearUp(rig_, solid_, centre, roll, drive_.raise * rig_.rideHeightCm * unitsPerCm);
            const Vec2 n = bodyFrame(roll).up;
            if (e && *e != 0) {
                centre.x += n.x * *e;
                centre.y += n.y * *e;
            }
        }
        pushCaseOut(rig_, solid_, centre, roll, {});
        const double m = std::hypot(centre.x - before.x, centre.y - before.y);
        if (k > 0 && m < wayTuning_.stall * ds) {
            way_.end = s;
            way_.wedged = true;
            break;
        }
        s += m;
        Ghost point = ghost(centre, roll);
        point.along = s;
        way_.points[way_.count++] = point;
    }
}

// The ghost `along` the way: between its steps; past its end, at its end.
Ghost Stepper::wayAt(double along) const {
    std::size_t j = 1;
    while (j < way_.count && way_.points[j].along < along) {
        ++j;
    }
    if (j >= way_.count) {
        return way_.points[way_.count - 1];
    }
    const Ghost& A = way_.points[j - 1];
    const Ghost& B = way_.points[j];
    const double u = math::clamp((along - A.along) / std::max(1e-6, B.along - A.along), 0, 1);
    return ghost({math::lerp(A.centre.x, B.centre.x, u), math::lerp(A.centre.y, B.centre.y, u)},
                 A.roll + math::wrapPi(B.roll - A.roll) * u);
}

// The way's direction `look` on: between the ghost's fitted places (the body's own, off its fit by its
// springs, is not on the way).
std::optional<Vec2> Stepper::wayDirection() const {
    if (way_.count < 3) {
        return std::nullopt;
    }
    std::size_t m = 2;
    while (m < way_.count - 1 && way_.points[m].along - way_.points[1].along < wayTuning_.look) {
        ++m;
    }
    const Vec2 d = way_.points[m].centre - way_.points[1].centre;
    const double l = std::hypot(d.x, d.y);
    return l > 1e-6 ? std::optional<Vec2>(Vec2{d.x / l, d.y / l}) : std::nullopt;
}

// The way ahead, found before the drive - or now: with the steering let go, the way it goes as it
// stops.
void Stepper::wayAhead() {
    if (!hasWay_) {
        buildWay(groundSpeed_, aimSpeed_, gp_.swingSeconds);
    }
}

// The drive: along the body's way ahead (up a wall's foot as the ghost rises onto it), slowing toward
// its end from where it would still stop braking; else as the steering points.
void Stepper::drive() {
    Vec2 want{0, 0};
    const bool steering = steerLength_ != 0;
    const double sp = speed_;
    capped_ = false;
    anticipation_ = 0;
    posture_ = 1;
    // Stuck: pushed by the steering, the body going on the drive's way at under a quarter of its speed
    // for 0.2 s. Its feet are then aimed as if it went, a stride on, the way it is pushed. (Wedged by
    // its case's corner in a hollow under an overhang, the feet aimed where it stood, it stood.)
    stalled_ = steering && st_.stallSeconds > 0.2;
    double spW = sp; // the steering's speed; under a ceiling its walk's
    const int latch = st_.latch.value_or(0);

    if (st_.striding) {
        want = tangent_ * (latch * sp);
    } else if (steering) {
        want = latch != 0 ? Vec2{forward0_.x * latch * sp, forward0_.y * latch * sp}
                          : Vec2{steer_.x * sp, steer_.y * sp};
        if (latch != 0 && !st_.air) {
            const double v0 = std::hypot(st_.driveVelocity.x, st_.driveVelocity.y);
            buildWay(v0, sp, gaitParams(rig_, v0 / unitsPerMetre, gaitOptions_).swingSeconds);
            // Only where the way rises off the body's surface - a wall's foot, a step up. Over an edge
            // it goes on along its body, out over the edge, its feet pulling it round: driven along the
            // way down the face, its case's back end ran into the edge.
            const std::optional<Vec2> wd = wayDirection();
            if (wd && math::dot(*wd, up0_) > 0) {
                want = {wd->x * sp, wd->y * sp};
            }
            // How far the way rises off the body's surface ahead (in half a second, 4 units at least):
            // the crouch before it; and how far it rises within `anticipationNear`: the body is on its
            // rise already, the crouch let go (squash, then stretch). The speed's posture only where
            // the way goes on straight: leaning into it, its nose met the top of a wall it went over.
            {
                const Vec2 tl{forward0_.x * latch, forward0_.y * latch};
                const double sL = 0.5 * v0 + 4;
                double up = 0;
                double upNear = 0;
                double bend = 0;
                for (std::size_t k = 1; k + 1 < way_.count && way_.points[k].along <= sL; ++k) {
                    const Vec2 d = way_.points[k + 1].centre - way_.points[k].centre;
                    const double r = std::atan2(math::dot(d, up0_), math::dot(d, tl));
                    up = std::max(up, r);
                    bend = std::max(bend, std::abs(r));
                    if (way_.points[k].along < body_.anticipationNear) {
                        upNear = std::max(upNear, r);
                    }
                }
                anticipation_ = body_.anticipationCm * math::smoothstep(up / (std::numbers::pi / 4)) *
                                (1 - math::smoothstep(upNear / (std::numbers::pi / 12))) *
                                std::min(1.0, v0 / unitsPerMetre);
                posture_ = 1 - math::smoothstep(bend / (std::numbers::pi / 8));
            }
            // The outside pair travels farther when a transfer also turns
            // the case. Include this arc in the distance covered per swing.
            if (drive_.adaptiveGait) {
                const double arm = std::max(1.0, 0.5 * rig_.widthCm * unitsPerCm);
                const double turn = std::abs(math::wrapPi(wayAt(arm).roll - st_.roll.x));
                bend_ = math::smoothstep(turn / (std::numbers::pi / 4));
                // Crossing an opening costs extra reach along the stance.
                // Measure it between the pairs rather than slowing down for
                // the entire overhang.
                const double spacing = std::max(0.5, wayTuning_.stepLength);
                double gap = 0;
                for (double d = -arm; d <= 1.5 * arm; d += spacing) {
                    const Vec2 p = st_.centre + forward0_ * (d * latch);
                    if (!solid_(p.x, p.y) && !collision::surfaceOnLine(solid_, p, up0_, 0, legLength(rig_))) {
                        gap += spacing;
                    }
                }
                const double limit = transferSpeed_ / (1 + std::hypot(turn, gap / arm));
                const double tau = gaitParams(rig_, 0, gaitOptions_).swingSeconds;
                if (st_.terrainSpeed <= 0) {
                    st_.terrainSpeed = limit;
                }
                st_.terrainSpeed = math::lerp(st_.terrainSpeed, limit, 1 - std::exp(-dt_ / tau));
                if (st_.terrainSpeed < sp) {
                    want = want * (st_.terrainSpeed / sp);
                }
            }
            // At `creep` of its speed at least - its legs' reach stops it: the way's end is the ghost's,
            // the body's feet still hold it (round the end of a slab up onto its top it stopped for
            // good).
            if (way_.end) {
                const double vb = std::sqrt(2 * brake_ * *way_.end);
                const double vc = std::max(drive_.creep * sp, vb);
                if (vc < sp) {
                    want = {want.x * vc / sp, want.y * vc / sp};
                }
                capped_ = vb < 0.15 * sp;
            }
            // If a wall is too steep to grip, the trailing pair must not drag the
            // case out over a drop while the other feet keep searching below it.
            if (inp_.clingDeg < 90 && up0_.y < -0.8) {
                const double margin = 0.25 * rig_.bodyLengthCm * unitsPerCm;
                const double stop = v0 * v0 / (2 * std::max(1.0, brake_));
                const double reach = legLength(rig_);
                const Vec2 ahead = forward0_ * latch;
                for (double d = margin; d <= margin + std::min(stop + 2, reach); d += 1) {
                    const Vec2 p = st_.centre + ahead * d;
                    if (!collision::surfaceOnLine(solid_, p, up0_, 0, reach)) {
                        const double safe = std::sqrt(2 * brake_ * std::max(0.0, d - margin - 1));
                        const double limit = std::min(safe, math::length(want));
                        want = ahead * limit;
                        break;
                    }
                }
            }
        }
        // Hanging - its up turned down, under a ceiling or an overhang: no faster than its walk with
        // one foot up at a time, three always holding. (Trotting under a floor across its trapdoor, two
        // feet held, one let go: it fell.)
        if (!st_.air && !drive_.adaptiveGait) {
            const double hk =
                math::smoothstep((up0_.y - drive_.hangFrom) / (drive_.hangTo - drive_.hangFrom));
            const double wl = std::hypot(want.x, want.y);
            spW = math::lerp(sp, std::min(sp, drive_.hangSpeed * std::sqrt(rig_.size)), hk);
            if (wl > spW) {
                want = {want.x * spW / wl, want.y * spW / wl};
            }
        }
    }

    // Against the level, its case touching it: along it, at the same speed (toward a wall with its nose
    // up, up the wall).
    {
        const double w0 = std::hypot(want.x, want.y);
        driveSpeedLimit_ = spW;
        st_.wantDirection =
            w0 > 0.5 * spW ? std::optional<Vec2>(Vec2{want.x / w0, want.y / w0}) : std::nullopt;
        for (std::size_t i = 0; i < st_.contacts.count; ++i) {
            const Vec2 nc = st_.contacts.directions[i];
            const double k = math::dot(want, nc);
            if (k < 0) {
                want = {want.x - nc.x * k, want.y - nc.y * k};
            }
        }
        const double w1 = std::hypot(want.x, want.y);
        if (w1 > 0.15 * w0) {
            want = {want.x * w0 / w1, want.y * w0 / w1};
        }
        // Pushed and not going - into the level, held back by its legs' reach or stopped at its way's
        // end: its feet look for holds that way.
        st_.blocked = (w0 > 0 && (w1 <= 0.15 * w0 || st_.clipped)) || capped_ || stalled_;
    }
    st_.contacts.count = 0;
    st_.clipped = false;
    st_.wantedVelocity = want;

    // Where the feet aim: along the way at the speed it goes; stopped at its end, still ahead to it.
    aimSpeed_ = steering ? (capped_ ? sp : std::hypot(want.x, want.y)) : 0;
    const double previousSpeed = math::dot(st_.driveVelocity, forward0_);
    if (st_.striding && inp_.profile) {
        const double direction = sign(math::dot(st_.driveVelocity, tangent_));
        const bool braking = !steering || (direction != 0 && latch != direction);
        double speed = braking ? inp_.profile->braking : inp_.profile->moving;
        if (groundLimit_) {
            speed = std::min(speed, *groundLimit_);
        }
        st_.driveVelocity = tangent_ * (speed * (braking ? direction : latch));
    } else if (!st_.air) {
        const double wl = std::hypot(want.x, want.y);
        const double dx = want.x - st_.driveVelocity.x;
        const double dy = want.y - st_.driveVelocity.y;
        const double dl = std::hypot(dx, dy);
        const bool reversing = st_.striding && math::dot(want, st_.driveVelocity) < 0;
        const double am =
            (reversing || wl < std::hypot(st_.driveVelocity.x, st_.driveVelocity.y) ? brake_ : accel_) * dt_;
        if (dl > am) {
            st_.driveVelocity.x += dx / dl * am;
            st_.driveVelocity.y += dy / dl * am;
        } else {
            st_.driveVelocity = want;
        }
    }
    // The steering's own speed - started and stopped by it at its acceleration and braking - and its
    // rate along the body, through 0.1 s: the body's nod and shift follow it. Not the drive's: slowed
    // toward its way's end over the top of a face, the body was carried on over its feet and held its
    // case against the face's top.
    {
        const double dv =
            math::clamp((steering && !st_.air ? sp : 0) - st_.keySpeed, -brake_ * dt_, accel_ * dt_);
        st_.keySpeed = st_.keySpeed + dv;
        if (dt_ > 0) {
            const double change =
                st_.striding ? math::dot(st_.driveVelocity, forward0_) - previousSpeed : st_.direction * dv;
            st_.keyAcceleration += (change / dt_ - st_.keyAcceleration) * (1 - std::exp(-dt_ / 0.1));
        }
    }
    updateGait();
}

// The speed along the body says which end leads. The gait goes by the whole speed.
void Stepper::updateGait() {
    const double vAlong = math::dot(st_.driveVelocity, forward0_);
    if (std::abs(vAlong) > 2) {
        st_.direction = sign(vAlong);
    }
    groundSpeed_ = st_.air ? 0 : std::hypot(st_.driveVelocity.x, st_.driveVelocity.y);
    const double v = groundSpeed_ / unitsPerMetre;
    gp_ = gaitParams(rig_, v, gaitOptions_);
    moving_ = v > 0.03;
}

} // namespace prkos::crawler::detail
