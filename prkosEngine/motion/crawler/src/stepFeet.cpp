// The feet: where a swing aims, when a standing foot lifts, a swing's path, a foot with no footing.
#include "stepper.hpp"

#include "prkos/collision/surface.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/math/spring.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace prkos::crawler::detail {

namespace {
// Rounds halves up, as the prototype this is ported from did.
double roundHalfUp(double v) {
    return std::floor(v + 0.5);
}
// The way a swinging foot is lifted at the carry c: turned from the normal of the surface it leaves to
// the one's it reaches by its turn (kept continuous as the aim moves - from a thin plate's underside
// to its top, round its end).
Vec2 swingNormal(const FootState& F, double c) {
    const double a = std::atan2(F.normalFrom.y, F.normalFrom.x) + F.turnRad.value_or(0) * c;
    return {std::cos(a), std::sin(a)};
}
// That turn: the shorter way between the two normals, or the way nearest to the turn it had.
double swingTurn(const FootState& F) {
    double d =
        math::wrapPi(std::atan2(F.normalTo.y, F.normalTo.x) - std::atan2(F.normalFrom.y, F.normalFrom.x));
    if (F.turnRad) {
        d += 2 * std::numbers::pi * roundHalfUp((*F.turnRad - d) / (2 * std::numbers::pi));
    }
    return d;
}
} // namespace

std::size_t Stepper::swinging() const {
    std::size_t n = 0;
    for (const FootState& F : st_.feet) {
        n += F.mode == FootMode::Swing ? 1 : 0;
    }
    return n;
}

// A swing lifted, carried and put down: up off its surface first, carried to its place (minimum jerk),
// then down onto it along its normal. At u, its carry (0 -> 1) and its lift (0 -> 1 -> 0).
double Stepper::carryAt(double u) const {
    return math::carry(u, gait_.liftOff, gait_.plant);
}
double Stepper::humpAt(double u) const {
    return math::hump(u, gait_.rise, gait_.fall);
}

// The ankle: over the foot's contact along the surface's normal there.
Vec3 Stepper::ankleOver(Vec3 foot, Vec2 normal) const {
    return {foot.x + normal.x * rig_.ankleCm * unitsPerCm, foot.y + normal.y * rig_.ankleCm * unitsPerCm,
            foot.z};
}

// A swinging foot whose ankle is nearer its hip than the folded leg reaches is moved out to it sideways -
// in depth, its leg spread out (the sprawled leg's abduction), along the projection's depth so that
// where it is drawn does not change -, smoothly (a polynomial smooth maximum, C1). In the picture plane
// it could not: up a wall close to the hip every way along the wall turned over as the foot passed the
// hip.
Vec3 Stepper::outOfFold(std::size_t leg, Vec3 foot, Vec2 normal) const {
    const double rF = foldRadius_;
    const double kF = foldBand;
    const Vec3 h = hips_[leg];
    const Vec3 e = ankleOver(foot, normal) - h;
    const double r = math::length(e);
    if (r > rF + kF) {
        return {0, 0, 0};
    }
    const double g = math::clamp(0.5 + 0.5 * (r - rF) / kF, 0, 1);
    const double r2 = math::lerp(rF, r, g) + kF * g * (1 - g);
    const double side = sign(legDepth_[leg] - h.z);
    const Vec3 k = depthWay_ * (side != 0 ? side : 1);
    const double b = math::dot(e, k);
    const double sl = -b + std::sqrt(std::max(0.0, b * b - r * r + r2 * r2));
    return k * sl;
}

// Where a swing aims: the leg's neutral place where the body will be at the touchdown, half the
// stance's travel further (Raibert's neutral point) - along the way ahead -, on the surface nearest to
// it that the leg will reach. `keep` is the target a swing already has: a fresh aim far from it is
// taken only when the present one is no longer footing the leg reaches (down stairs the aim went from
// one step to the next mid-swing and the foot jerked after it).
Aim Stepper::aim(std::size_t i, double timeLeft, const Vec3* keep) {
    wayAhead();
    const Travel tr = travel(stalled_ ? aimSpeed_ : groundSpeed_, aimSpeed_, timeLeft);
    const LegRig& leg = rig_.legs[i];
    const double sM = tr.distance + halfStance(tr.speed);
    Ghost gM = wayAt(way_.off + sM);
    Ghost gT = wayAt(way_.off + tr.distance);
    // Stuck where its way ends with the ghost wedged as the body is - not where the footing ends:
    // straight on the drive's way, as it stands. (At a slab's end, slowing to its way's end, it stepped
    // on over the edge and fell.)
    if (stalled_ && st_.wantDirection && way_.wedged && *way_.end - way_.off < sM) {
        const Vec2 u = *st_.wantDirection;
        gM = ghost({st_.centre.x + u.x * sM, st_.centre.y + u.y * sM}, st_.roll.x);
        gT = ghost({st_.centre.x + u.x * tr.distance, st_.centre.y + u.y * tr.distance}, st_.roll.x);
    }
    FootholdQuery query;
    query.hipAtTouchdown = inp_.projection.project(toWorld(gT.position, gT.rotation, leg.hip));
    query.hip = inp_.projection.project(toWorld(gM.position, gM.rotation, leg.hip));
    query.out = {gM.forward.x * leg.forward, gM.forward.y * leg.forward};
    // Keep the landing nearer the hips on a steep approach, with room for
    // the case to turn over the lip before this foot has to lift again.
    Vec3 neutral = leg.neutral;
    neutral.x = math::lerp(neutral.x, leg.hip.x, 0.3 * bend_);
    query.place = inp_.projection.project(toWorld(gM.position, gM.rotation, neutral));
    query.bodyUp = gM.up;
    query.depth = legDepth(leg);
    std::optional<Foothold> fh = findFoothold(rig_, solid_, inp_.clingDeg, query);
    if (keep != nullptr) {
        const Vec2 kq = inp_.projection.project(*keep);
        if (!fh ||
            std::hypot(fh->point.x - kq.x, fh->point.y - kq.y) > gait_.jump * rig_.reachCm * unitsPerCm) {
            query.place = kq;
            const std::optional<Foothold> kh = findFoothold(rig_, solid_, inp_.clingDeg, query);
            if (kh && std::hypot(kh->point.x - kq.x, kh->point.y - kq.y) < 1) {
                fh = kh;
            }
        }
    }
    if (!fh) {
        return {};
    }
    return {false, fh->point, fh->normal, legDepth_[i], gT.position, gT.rotation};
}

// A leg near its limits: the ankle nearer the hip than the folded leg reaches (unless `farOnly`), or
// nearly as far as the stretched one.
bool Stepper::atLimit(std::size_t leg, Vec3 foot, Vec2 normal, bool farOnly) const {
    const double d = math::length(ankleOver(foot, normal) - hips_[leg]) / unitsPerCm;
    return (!farOnly && d < std::abs(rig_.femurCm - rig_.tibiaCm) + 6) ||
           d > 0.95 * (rig_.femurCm + rig_.tibiaCm);
}

void Stepper::startSwing(std::size_t i, double swingSeconds, const Aim& target) {
    FootState& F = st_.feet[i];
    F.mode = FootMode::Swing;
    F.swingProgress = 0;
    F.swingSeconds = swingSeconds;
    F.swingFrom = F.position;
    F.normalFrom = F.ankleNormal;
    F.swingTo = inp_.projection.lift(target.point, target.depth);
    F.normalTo = target.normal;
    F.stride.reset();
    F.lift.reset();
    F.lastLiftSeconds = st_.timeSeconds;
    F.pendingPhase.reset();
    F.snap.reset();
    F.turnRad.reset();

    // No quicker round its hip than a swing on flat ground at 2.5 m/s: its way from the hip - from
    // where it stands to where it lands, the body's then - turns at the rate of its length over its
    // nearest pass by the hip; a longer time where that is more, `turnMax` times at most. (In the same
    // time a swing from a floor to the face over it, far past its hip, whipped the knee round.)
    {
        const LegRig& leg = rig_.legs[i];
        const Vec3 m0 = toModel(position_, rotation_, ankleOver(F.swingFrom, F.normalFrom)) - leg.hip;
        const Vec3 m1 =
            toModel(target.bodyPosition, target.bodyRotation, ankleOver(F.swingTo, F.normalTo)) - leg.hip;
        const Vec3 dm = m1 - m0;
        const double dd = math::dot(dm, dm);
        const double u = dd > 1e-9 ? math::clamp(-math::dot(m0, dm) / dd, 0, 1) : 0;
        const double dmin = math::length(math::madd(m0, dm, u));
        F.sweep = std::sqrt(dd) / std::max(dmin, 1.0);
        F.swingLengthCm = math::length(F.swingTo - F.swingFrom) / unitsPerCm;
        F.swingSeconds = swingSeconds * math::clamp(F.sweep / gait_.turn, 1, gait_.turnMax);
    }
    F.aimFiltered = F.swingTo;
    F.aimNormalFiltered = F.normalTo;

    // The surfaces facing opposite ways - a thin plate's underside and top: round the end nearer the
    // middle between the two places, the way out of the level there; none there, over the body's up.
    double d = swingTurn(F);
    if (std::abs(d) > 170 * degToRad) {
        const Vec2 m = inp_.projection.project(math::lerp(F.swingFrom, F.swingTo, 0.5));
        struct Side {
            double sg;
            double r;
            double up;
        };
        std::array<Side, 2> sides{};
        const std::array<double, 2> signs{1, -1};
        for (std::size_t k = 0; k < 2; ++k) {
            const double sg = signs[k];
            const double a = std::atan2(F.normalFrom.y, F.normalFrom.x) + sg * std::numbers::pi / 2;
            const Vec2 u{std::cos(a), std::sin(a)};
            const std::optional<double> r =
                solid_(m.x, m.y) ? collision::leaveDistance(solid_, m, u, 40) : std::nullopt;
            sides[k] = {sg, r ? *r : std::numeric_limits<double>::infinity(), math::dot(u, up_)};
        }
        const Side& b = sides[0].r != sides[1].r ? (sides[0].r < sides[1].r ? sides[0] : sides[1])
                                                 : (sides[0].up >= sides[1].up ? sides[0] : sides[1]);
        d = b.sg * std::abs(d);
    }
    F.turnRad = d;
}

bool Stepper::inLevel(Vec3 point) const {
    const Vec2 d = inp_.projection.project(point);
    return solid_(d.x + up_.x * 0.3, d.y + up_.y * 0.3);
}

// A foot let go at its leg's limit is dragged by it: toward the hip, to `holdReach`; where that is
// inside the level, round the circle of that radius about the hip, up (the body's up), to the nearest
// free point - over the top, round its edge, down its face. (The nearer way out, up or sideways,
// switched as the foot went deeper: a jump at a ledge's edge.)
Drag Stepper::dragTo(std::size_t i, Vec3 p) const {
    const FootState& F = st_.feet[i];
    const Vec3 h = hips_[i];
    const Vec3 a = ankleOver(p, F.ankleNormal);
    const double d = math::length(a - h);
    // Its leg no longer stretched, the body come back over it: free, it reaches out and steps. (Kept
    // there, a foot dragged off a wall as the body fell stood on the floor under the hip and never
    // stepped.)
    if (d <= holdReach_ && !inLevel(p)) {
        return {p, d < 0.85 * holdReach_};
    }
    const double dz = a.z - h.z;
    const double rho = std::sqrt(std::max(1e-6, holdReach_ * holdReach_ - dz * dz));
    const double ang = std::atan2(a.y - h.y, a.x - h.x);
    const auto on = [&](double th) {
        return Vec3{h.x + rho * std::cos(th) - F.ankleNormal.x * rig_.ankleCm * unitsPerCm,
                    h.y + rho * std::sin(th) - F.ankleNormal.y * rig_.ankleCm * unitsPerCm, p.z};
    };
    const Vec3 q = on(ang);
    if (!inLevel(q)) {
        return {q, true};
    }
    const double sg = -std::sin(ang) * up_.x + std::cos(ang) * up_.y > 0 ? 1 : -1; // the way round that rises
    for (int k = 1; k <= 120; ++k) {
        if (inLevel(on(ang + sg * k * degToRad))) {
            continue;
        }
        double lo = k - 1; // the edge of the free part, to 1/16 degree
        double hi = k;
        for (int n = 0; n < 4; ++n) {
            const double m = (lo + hi) / 2;
            if (inLevel(on(ang + sg * m * degToRad))) {
                lo = m;
            } else {
                hi = m;
            }
        }
        return {on(ang + sg * hi * degToRad), false};
    }
    return {q, false};
}

// A foot in the air reaches out below its hip (`airReach`), in the body's frame; one that meets the
// level stands there - where its drawn point meets the profile -, or at its leg's limit is dragged; let
// go, it does not hold on.
void Stepper::airFoot(std::size_t i) {
    FootState& F = st_.feet[i];
    const LegRig& leg = rig_.legs[i];
    const Vec3 p0 = F.position;
    const double kD = 1 - std::exp(-dt_ / gait_.dragTauSeconds);
    // Let go standing: dragged if its leg is stretched; folded, it reaches down.
    if (F.mode != FootMode::Air) {
        F.probing = false;
        F.dragged = !st_.jump && F.mode == FootMode::Stance &&
                    math::length(ankleOver(F.position, F.ankleNormal) - hips_[i]) > 0.9 * holdReach_;
        F.airFromModel = F.drawnModel ? *F.drawnModel : toModel(position_, rotation_, F.position);
        if (st_.jump && F.mode == FootMode::Stance && st_.jump->footholds[i] &&
            leg.forward * st_.jump->run < 0 && st_.fallVelocity.y < 0) {
            // Finish straightening the trailing leg as the toe leaves the floor.
            F.airFromModel = toModel(position_, rotation_, F.position);
        }
        F.mode = FootMode::Air;
        F.airSeconds = 0;
    }
    F.airSeconds += dt_;
    if (F.dragged) {
        // Eased there through a first-order filter, and from where it was as it meets the level: let go
        // on a leg stretched to its limit, the foot was put on the circle at once, a jump in a frame.
        const Drag r = dragTo(i, F.position);
        F.position = math::lerp(F.position, r.point, kD);
        // Pulled clear of the level - and there, but for the filter's lag: it goes on with the body,
        // reaching down. (Let go at once, it met the level where it was and was dragged again, to and
        // fro in every frame.)
        if (r.free && math::length(F.position - r.point) <
                          0.5 + 1.5 * math::length(bodyVelocity_) * gait_.dragTauSeconds) {
            F.dragged = false;
            F.airFromModel = toModel(position_, rotation_, F.position);
            F.airSeconds = 0;
        }
        return;
    }
    Vec3 am{leg.neutral.x, leg.neutral.y - gait_.airReach * rig_.rideHeightCm, leg.neutral.z};
    double reach = math::smoothstep(F.airSeconds / 0.25);
    if (st_.jump) {
        // Fold the legs up on the rise, then reach for the ground as the case descends.
        const double descent = math::smoothstep(st_.fallVelocity.y / st_.jump->speed);
        // Lead the body by half the time a foot needs to hold. Compensate for
        // depth so both sides can touch the same floor on the same tick.
        const double lead = math::clamp(0.5 * gait_.letGoSeconds * st_.fallVelocity.x / unitsPerCm,
                                        -0.25 * rig_.reachCm, 0.25 * rig_.reachCm);
        const double depth = inp_.projection.lift({}, legDepth_[i]).y / unitsPerCm;
        const double drop =
            std::min(gait_.airReach * rig_.rideHeightCm, 0.5 * st_.fallVelocity.y * dt_ / unitsPerCm);
        am.x = leg.neutral.x + math::lerp(0.32 * (leg.hip.x - leg.neutral.x), lead, descent);
        am.y = leg.neutral.y + math::lerp(0.82 * rig_.rideHeightCm, -depth - drop, descent);
        const double fold = leg.forward * st_.jump->run > 0 ? 0.10 : 0.14;
        reach = math::smoothstep(std::max(F.airSeconds / fold, 1 + st_.fallVelocity.y / st_.jump->speed));
    }
    const Vec3 w = toWorld(position_, rotation_, math::lerp(F.airFromModel, am, reach));
    const Vec2 d = inp_.projection.project(w);
    if (!solid_(d.x, d.y)) {
        F.position = w;
        return;
    }
    // Inside the level: out the nearer way - up (the body's up) onto its surface, or sideways toward
    // the hip off its face. (Off a ledge the hind feet went deep inside the cliff, then were lifted
    // back onto its top.)
    const Vec2 hd = inp_.projection.project(hips_[i]);
    const Vec2 sd =
        normalized2(math::dot({hd.x - d.x, hd.y - d.y}, forward_) >= 0 ? forward_ : negated(forward_));
    const std::optional<collision::SurfacePoint> up = collision::surfaceAlong(solid_, d, up_, 40, 0);
    const std::optional<collision::SurfacePoint> side = collision::surfaceAlong(solid_, d, sd, 40, 0);
    const double inf = std::numeric_limits<double>::infinity();
    const double du = up ? std::hypot(up->point.x - d.x, up->point.y - d.y) : inf;
    const double ds = side ? std::hypot(side->point.x - d.x, side->point.y - d.y) : inf;
    const std::optional<collision::SurfacePoint>& ex = ds < du ? side : up;
    if (!ex) {
        F.position = w;
        return;
    }
    F.position = inp_.projection.lift(ex->point, w.z);
    if (st_.noGripSeconds > 0) {
        return;
    }
    // Folded is fine: falling onto it, the body is lifted off by the legs as they stand.
    // On landing the legs absorb the vertical speed. Only the run carries on.
    const Vec3 velocity = st_.jump ? Vec3{st_.fallVelocity.x, 0, 0} : bodyVelocity_;
    const Vec3 ahead = F.position - velocity * gait_.letGoSeconds;
    if (!atLimit(i, F.position, ex->normal, true) && !atLimit(i, ahead, ex->normal, true)) {
        F.mode = FootMode::Stance;
        F.contact = ex->point;
        F.surfaceNormal = ex->normal;
        F.ankleNormal = ex->normal;
    } else {
        F.dragged = true;
        F.position = math::lerp(p0, dragTo(i, F.position).point, kD);
    }
}

// Distance the hip can travel in a unit direction before the leg reaches
// the edge of its working range. Keep a little flexion for the knee.
double Stepper::reachMargin(std::size_t i, Vec2 direction) const {
    const auto& foot = st_.feet[i];
    const Vec3 e = hips_[i] - ankleOver(foot.position, foot.ankleNormal);
    const double ed = e.x * direction.x + e.y * direction.y;
    const double reach = 0.92 * legLength(rig_);
    return -ed + std::sqrt(std::max(0.0, ed * ed - (math::dot(e, e) - reach * reach)));
}

// The standing feet, taken by their kinematic margin - how far the body can still go the way it goes
// before the leg lets go -, the least first: the free gait's rule (McGhee & Iswandhi 1979). (Taken in
// their order, one front foot stepped again and again up a wall, the crawl's one swing always its, while
// the other waited at the wall's foot with its leg stretched to its limit.)
void Stepper::liftStandingFeet() {
    std::array<FootState, legCount>& feet = st_.feet;
    const std::size_t maxSwing = gp_.dutyFactor >= 0.7 ? 1 : 2;
    const double vS = groundSpeed_;
    const bool going = vS > 1;
    const Vec2 uV = going ? Vec2{st_.driveVelocity.x / vS, st_.driveVelocity.y / vS} : Vec2{};
    const double inf = std::numeric_limits<double>::infinity();
    std::array<double, legCount> margin{};
    std::array<std::size_t, legCount> order{0, 1, 2, 3};
    for (std::size_t i = 0; i < legCount; ++i) {
        if (!going || feet[i].mode != FootMode::Stance) {
            margin[i] = inf;
            continue;
        }
        margin[i] = reachMargin(i, uV);
    }
    // A stable sort of four: equal margins keep the legs' order.
    for (std::size_t a = 1; a < legCount; ++a) {
        for (std::size_t b = a; b > 0 && margin[order[b]] < margin[order[b - 1]]; --b) {
            std::swap(order[b], order[b - 1]);
        }
    }

    for (const std::size_t i : order) {
        FootState& F = feet[i];
        if (F.mode != FootMode::Stance) {
            continue;
        }
        const bool crossed = std::floor(phaseBefore_ - offsets_[i]) < std::floor(st_.phase - offsets_[i]);
        if (crossed && (moving_ || errors_[i] > tolerance_ || st_.blocked)) {
            F.pendingPhase = st_.phase;
        }
        if (F.pendingPhase && st_.phase - *F.pendingPhase > 0.15) {
            F.pendingPhase.reset();
        }
        // Up now, out of its turn: out of the leg's reach; or its leg near folded (lifted from nearer
        // the hip, up a stair's step under it, the foot had no room to rise); or far from its place and
        // behind it, the way it goes (ahead of it is where the way ahead puts a foot: up a wall's foot,
        // the body still behind, a front foot was lifted as soon as it was down). A lift leaves `keep`
        // feet standing at least.
        const bool over = atLimit(i, F.position, F.ankleNormal, false);
        const bool near =
            math::length(ankleOver(F.position, F.ankleNormal) - hips_[i]) < foldRadius_ + 0.5 * foldBand;
        const bool behind =
            !going || !moving_ ||
            math::dot({F.contact.x - neutralDrawn_[i].x, F.contact.y - neutralDrawn_[i].y}, uV) < 0;
        // A trailing leg needs a full swing's notice when a change of
        // slope is about to exhaust its reach.
        const bool shortOfRoom = drive_.adaptiveGait && going && behind && margin[i] < vS * gp_.swingSeconds;
        const bool forced =
            over || near || shortOfRoom || (errors_[i] > 0.55 * rig_.reachCm * unitsPerCm && behind);
        const bool left = static_cast<int>(standing()) - 1 >= drive_.keep;
        if (!((F.pendingPhase && swinging() < maxSwing && left) ||
              (forced && swinging() < 2 && st_.timeSeconds - F.lastLiftSeconds > 0.1 && (left || over)))) {
            continue;
        }
        const double T = gp_.swingSeconds;
        const Aim a = aim(i, T, nullptr);
        // No footing in reach: a leg past its limit lets go, else it stands. Footing where it stands: no
        // step.
        if (a.none) {
            if (over) {
                airFoot(i);
            } else {
                F.pendingPhase.reset();
            }
            continue;
        }
        if (!over && std::hypot(a.point.x - F.contact.x, a.point.y - F.contact.y) <
                         (st_.blocked ? 1 : 0.5) * tolerance_) {
            F.pendingPhase.reset();
            continue;
        }
        startSwing(i, T, a);
    }
}

void Stepper::swingFoot(std::size_t i) {
    FootState& F = st_.feet[i];
    F.swingProgress = std::min(1.0, F.swingProgress + dt_ / F.swingSeconds);
    if (F.swingProgress < gait_.retarget) {
        // Re-aimed as the body goes on, smoothly, and less as it nears its end (stopped at once at 3/4,
        // the foot's speed stepped); none found: the one it goes to is kept. Through two first-order
        // filters (one of them stepped the foot's speed where the aim jumped), its normal too.
        const Aim a =
            aim(i, (1 - F.swingProgress) * F.swingSeconds, F.swingProgress > 0.25 ? &F.swingTo : nullptr);
        const double k = (1 - std::exp(-dt_ / 0.05)) *
                         (1 - math::smoothstep((F.swingProgress - gait_.retarget + 0.2) / 0.2));
        if (!a.none) {
            const double k1 = 1 - std::exp(-dt_ / 0.03);
            F.aimFiltered = math::lerp(F.aimFiltered, inp_.projection.lift(a.point, a.depth), k1);
            F.aimNormalFiltered = normalized2(lerp2(F.aimNormalFiltered, a.normal, k1));
        }
        F.swingTo = math::lerp(F.swingTo, F.aimFiltered, k);
        F.normalTo = normalized2(lerp2(F.normalTo, F.aimNormalFiltered, k));
    } else {
        // Then onto the surface by the touchdown: re-aimed from one stair's step to the next, the eased
        // target was left in the corner between them and the foot stood inside the step.
        if (!F.snap) {
            const Vec2 aimPoint = inp_.projection.project(F.swingTo);
            auto h = collision::surfaceAlong(solid_, aimPoint, F.normalTo, 6, 6);
            if (drive_.adaptiveGait && !h) {
                // In the bend between two faces the filtered aim can be deep
                // inside a crest. Recover the face on the hip's side.
                h = collision::surfaceAlong(solid_, aimPoint, up_, 0.55 * legLength(rig_), 6);
            }
            F.snap = FootState::Snap{F.swingProgress, F.swingTo, F.normalTo,
                                     h ? inp_.projection.lift(h->point, F.swingTo.z) : F.swingTo,
                                     h ? h->normal : F.normalTo};
            // On a steep crest the far face can drop out of reach while the
            // case turns. Slide the destination back along that face before
            // planting, keeping the correction inside the last arc.
            if (drive_.adaptiveGait && h) {
                const Vec2 tangent{-h->normal.y, h->normal.x};
                const double dir = sign(math::dot(inp_.projection.project(hips_[i]) - h->point, tangent));
                const double time = (1 - F.swingProgress) * F.swingSeconds;
                const Vec3 hip = hips_[i] + bodyVelocity_ * time;
                for (double d = 0.5; d <= 0.4 * legLength(rig_) &&
                                     math::length(ankleOver(F.snap->to, F.snap->normalTo) - hip) > holdReach_;
                     d += 0.5) {
                    const auto p =
                        collision::surfaceOnLine(solid_, h->point + tangent * (d * dir), h->normal, 1.5, 1.5);
                    if (!p) {
                        break;
                    }
                    F.snap->to = inp_.projection.lift(*p, F.swingTo.z);
                }
            }
        }
        const FootState::Snap& snap = *F.snap;
        const double w =
            math::smoothstep((F.swingProgress - snap.progress) / std::max(1e-6, 1 - snap.progress));
        F.swingTo = math::lerp(snap.from, snap.to, w);
        F.normalTo = normalized2(lerp2(snap.normalFrom, snap.normalTo, w));
    }

    // The lift: off the surface it leaves, onto the one it reaches (along their normals, turned between
    // as it is carried), at least `lift`, more where the level between is nearer than the path.
    F.turnRad = swingTurn(F);
    double need = gait_.lift * rig_.kneeHeightCm * unitsPerCm;
    const auto at = [&](double u) { return math::lerp(F.swingFrom, F.swingTo, carryAt(u)); };
    for (int k = 1; k < 8; ++k) {
        const double u = k / 8.0;
        const double b = humpAt(u);
        if (b < 0.25) {
            continue;
        }
        const Vec2 nl = swingNormal(F, carryAt(u));
        const Vec2 d = inp_.projection.project(at(u));
        const std::optional<collision::SurfacePoint> h = collision::surfaceAlong(
            solid_, d, nl, 0.8 * rig_.heightCm * unitsPerCm, rig_.heightCm * unitsPerCm);
        if (!h) {
            continue;
        }
        need = std::max(need, (gait_.clearance * rig_.kneeHeightCm * unitsPerCm -
                               math::dot({d.x - h->point.x, d.y - h->point.y}, nl)) /
                                  b);
    }
    // The lift follows what it needs through a critically damped filter: its speed does not step (a
    // first-order one turned the foot's path at once).
    if (!F.lift) {
        F.lift = need;
        F.liftRate = 0;
    } else {
        const math::Spring s = math::springStep({*F.lift, F.liftRate}, need, 45, 1, dt_);
        F.lift = s.x;
        F.liftRate = s.v;
    }
    {
        const Vec2 nl = swingNormal(F, carryAt(F.swingProgress));
        F.position = math::madd(at(F.swingProgress), {nl.x, nl.y, 0},
                                std::max(0.0, *F.lift) * humpAt(F.swingProgress));
        if (drive_.adaptiveGait && F.swingProgress < 1) {
            const Vec2 p = inp_.projection.project(F.position);
            // At a ridge the face normal can change sides mid-swing. Lift
            // vertically over the ridge to keep the claw's travel continuous.
            const Vec2 clear = nl.y < -0.2 && up0_.y < -0.25 ? Vec2{0, -1} : nl;
            if (solid_(p.x + 0.1 * clear.x, p.y + 0.1 * clear.y)) {
                if (const auto touch = collision::surfaceOnLine(solid_, p, clear, 0.5 * legLength(rig_), 0)) {
                    F.position = inp_.projection.lift(*touch + clear * 0.12, F.position.z);
                }
            }
        }
    }
    // Make room for a folded knee in depth. Carry the correction through touchdown
    // when the stance uses the same adjustment. Otherwise fade it at both ends.
    {
        const Vec3 o = outOfFold(i, F.position, F.ankleNormal);
        const double w = drive_.adaptiveGait ? 1
                                             : math::smoothstep(F.swingProgress / 0.15) *
                                                   math::smoothstep((1 - F.swingProgress) / 0.15);
        F.position = math::madd(F.position, o, w);
    }
    if (F.swingProgress >= 1) {
        const auto contact = inp_.projection.project(F.swingTo);
        const auto outside = contact + F.normalTo * 0.5;
        const auto inside = contact - F.normalTo * 0.5;
        if (drive_.adaptiveGait && (atLimit(i, F.position, F.ankleNormal, true) ||
                                    solid_(outside.x, outside.y) || !solid_(inside.x, inside.y))) {
            airFoot(i);
            F.probing = true;
            return;
        }
        if (!drive_.adaptiveGait) {
            F.position = F.swingTo;
        }
        F.mode = FootMode::Stance;
        F.contact = contact;
        F.surfaceNormal = F.normalTo;
        F.touchdownSeconds = st_.timeSeconds;
        F.touchdownSpeed = groundSpeed_;
        F.touchdownSpan = math::clamp(0.5 * gp_.stanceSeconds, 0.15, 0.3);
    }
}

void Stepper::gatherFeet() {
    const auto& jump = *st_.jump;
    const double place =
        math::smoothstep((jump.seconds + State::Jump::gatherSeconds) / State::Jump::crouchSeconds);
    for (std::size_t i = 0; i < legCount; ++i) {
        if (!jump.footholds[i]) {
            continue;
        }
        auto& foot = st_.feet[i];
        const Vec3 target = inp_.projection.lift(*jump.footholds[i], legDepth_[i]);
        foot.position = math::lerp(foot.position, target + outOfFold(i, target, up_), place);
        if (place >= 1) {
            foot.contact = *jump.footholds[i];
            foot.surfaceNormal = up_;
            foot.mode = FootMode::Stance;
        }
    }
}

void Stepper::moveFeet() {
    foldRadius_ = foldRadius(rig_);
    depthWay_ = math::normalized(Vec3{-inp_.projection.shearX, inp_.projection.shearY, 1});
    holdReach_ = 0.95 * legLength(rig_);
    std::array<FootState, legCount>& feet = st_.feet;

    if (st_.air) {
        // A foot standing - from before, or met the level in the air - stands while its leg reaches it
        // (off a ledge the hind feet on its edge, the body falling away); let go, none.
        for (std::size_t i = 0; i < legCount; ++i) {
            const FootState& F = feet[i];
            if (st_.jump && F.mode == FootMode::Stance && st_.jump->footholds[i] &&
                rig_.legs[i].forward * st_.jump->run < 0 && st_.jump->seconds <= 0.06 &&
                st_.fallVelocity.y < 0 && !atLimit(i, F.position, F.ankleNormal, true)) {
                continue;
            }
            if (!(F.mode == FootMode::Stance && !atLimit(i, F.position, F.ankleNormal, false) &&
                  st_.noGripSeconds <= 0)) {
                airFoot(i);
            }
        }
        return;
    }
    // The feet in the air - holding on again, or with no footing in reach (over an edge, a gap) - go on
    // reaching out until they meet the level; one hanging, not just landed, steps as soon as there is
    // footing in reach.
    for (std::size_t i = 0; i < legCount; ++i) {
        FootState& F = feet[i];
        if (F.mode != FootMode::Air) {
            continue;
        }
        if (!F.dragged && (F.probing || F.airSeconds > 0.3)) {
            const double T = gp_.swingSeconds;
            const Aim a = aim(i, T, nullptr);
            if (!a.none) {
                startSwing(i, T, a);
                continue;
            }
        }
        airFoot(i);
        F.probing = true;
    }
    // On a tight bend keep a planted claw on the same pixel while giving a folded
    // knee room in depth. Always start from the leg's neutral depth to avoid drift.
    if (drive_.adaptiveGait) {
        for (std::size_t i = 0; i < legCount; ++i) {
            FootState& f = feet[i];
            if (f.mode == FootMode::Stance) {
                const Vec3 point = inp_.projection.lift(f.contact, legDepth_[i]);
                f.position = point + outOfFold(i, point, f.ankleNormal);
            }
        }
    }
    liftStandingFeet();
    for (std::size_t i = 0; i < legCount; ++i) {
        if (feet[i].mode == FootMode::Swing) {
            swingFoot(i);
        }
    }
}

// The feet's claws: spread on the surface (grip 1) along it, curled in as a foot swings; the ankle's
// normal eased from the surface left to the one reached.
void Stepper::curlClaws() {
    for (FootState& F : st_.feet) {
        const double target = F.mode == FootMode::Stance  ? 1
                              : F.mode == FootMode::Swing ? 1 - 0.85 * humpAt(F.swingProgress)
                                                          : 0.8;
        const double k = 1 - std::exp(-dt_ / 0.04);
        const Vec2 nT = F.mode == FootMode::Stance  ? F.surfaceNormal
                        : F.mode == FootMode::Swing ? swingNormal(F, carryAt(F.swingProgress))
                                                    : up_;
        F.grip += (target - F.grip) * k;
        F.ankleNormal = normalized2(
            {F.ankleNormal.x + (nT.x - F.ankleNormal.x) * k, F.ankleNormal.y + (nT.y - F.ankleNormal.y) * k});
    }
}

} // namespace prkos::crawler::detail
