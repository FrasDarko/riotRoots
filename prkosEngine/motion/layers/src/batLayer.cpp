#include "prkos/motion/layers/batLayer.hpp"

#include "prkos/math/easing.hpp"
#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::layers {
namespace {
using math::Vec3;

/// The shortest turn from one way to another, as a rotation vector.
Vec3 turnBetween(Vec3 from, Vec3 to) {
    const Vec3 axis = math::cross(from, to);
    const double sine = math::length(axis);
    if (sine < 1e-9) {
        return math::dot(from, to) < 0 ? Vec3{0, 0, std::numbers::pi} : Vec3{};
    }
    return axis * (std::atan2(sine, math::dot(from, to)) / sine);
}
Vec3 turned(Vec3 way, Vec3 turn, double share) {
    return math::normalized(math::rotate(math::expMap(turn * share), way));
}
/// What is left of a change, as in `Transition`.
double leftAt(double u) {
    const double v = 1 - std::clamp(u, 0., 1.);
    return v * v * v * (1 + 3 * u + 6 * u * u);
}
constexpr double fastestCmPerSecond = 2150, shortestFrame = 1. / 240; // (as in the composer)
constexpr double tooLate = 1e-4; ///< Seconds after a contact: nothing is planned for it any more.

double firmAt(const StrikeRules& rules, const Strike& strike) {
    const double t = strike.seconds;
    return math::smoothstep(t < 0 ? 1 + t / rules.firmBefore : 1 - t / rules.firmAfter);
}
} // namespace

BatLayer::Ways BatLayer::waysOf(const biped::Solved& solved) {
    const auto way = [&](biped::Bone bone) {
        return math::normalized(solved.bones[bone].end - solved.bones[bone].start);
    };
    return {way(biped::UpperarmR), way(biped::ForearmR), solved.attachments[0].direction};
}

Grasp BatLayer::graspOf(const biped::Body& body, const StrikeRules& rules, const Moment& now,
                        const Placement& at, const NeutralPose& pose, const Ways& ways) const {
    const auto into = [&](Vec3 world) { return intoNeutral(body, pose.centreCm, at, world); };
    const Vec3 box{at.box.x, at.box.y, 0};
    const Vec3 origin = into(box);
    const auto way = [&](Vec3 w) { return math::normalized(into(box + w) - origin); };
    const double unit = body.unitsPerCm();
    const Vec3 hub{now.box.x, now.box.y - rules.reach.hubUpCm * unit,
                   batSide_ * rules.reach.hubSideCm * unit};
    return {.upperArm = way(ways.upperArm),
            .forearm = way(ways.forearm),
            .bat = way(ways.bat),
            .hubCm = into(hub),
            .legsFree = now.legsFree,
            .turnDeg = now.turnDeg,
            .shoulderDeg = now.shoulderDeg};
}

BatLayer::Ways BatLayer::onArc(const biped::Body& body, const BatArcs& arcs, const StrikeRules& rules,
                               const Moment& now, const Strike& strike, Vec3 chestFront, bool afresh) {
    constexpr double d2r = std::numbers::pi / 180;
    // (all angles as the arc's: 0 the way she strikes, 90 up)
    ArcAngles angles = arcAt(arcs[strike.aim], strike.seconds);
    const auto& reach = body.bone(biped::UpperarmR).dof->a;
    constexpr double easyDeg = 30; // (an arm drawn back as far as it goes is no follow-through)
    const double front = reach.maxDeg - 90, back = reach.minDeg - 90 + easyDeg;
    if (strike.seconds < tooLate || afresh) {
        // Out of its reach, the arm goes back into it at the nearer end.
        armDeg_ = (front + back) / 2;
        // The arc comes from the bat's side and goes on to the other: behind her, if she faces the bat's.
        constexpr double clearly = .6;
        across_ = chestFront.z * batSide_ > clearly ? -1 : 1;
    }
    // (whole turns mean nothing here: it is always the angle next to the last one)
    const double byHer = angles.upperArm + strike.side * now.at.spinRad / d2r;
    const double arm = byHer + 360 * std::round((armDeg_ - byHer) / 360);
    if (strike.seconds <= 0) {
        return layers::waysOf(arcs, strike.aim, angles, strike.side, batSide_);
    }
    armDeg_ = arm;
    const double share = math::smoothstep(strike.seconds / rules.carry);
    const double within = std::clamp(arm, back, front);
    // The elbow and the wrist are bent as the arc has them where it has the arm. If she will be turned so far
    // at its end that the arm is elsewhere, they stay straight.
    constexpr double elsewhereDeg = 90;
    const BatKey& end = arcs[strike.aim].back();
    const double left = std::max(0., end.ms / 1000 - strike.seconds);
    const double then = std::clamp(
        arm - angles.upperArm + end.angles.upperArm + strike.side * now.spinDegPerSecond * left, back, front);
    const double bent = 1 - share * math::smoothstep(std::abs(then - end.angles.upperArm) / elsewhereDeg);
    angles.forearm = angles.upperArm + (angles.forearm - angles.upperArm) * bent;
    angles.bat = angles.upperArm + (angles.bat - angles.upperArm) * bent;
    Ways ways = layers::waysOf(arcs, strike.aim, angles, strike.side, batSide_);
    const math::Quat with = math::rotZ(strike.side * share * (arm - within) * d2r);
    // (a straight arm goes past her head, not away from the viewer)
    constexpr double past = .4;
    const double aside = across_ * std::max(past, bent);
    for (Vec3* way : {&ways.upperArm, &ways.forearm, &ways.bat}) {
        *way = math::rotate(with, math::normalized(Vec3{way->x, way->y, way->z * aside}));
    }
    return ways;
}

void BatLayer::change(const StrikeRules& rules, const std::optional<Strike>& strike, const Ways& to) {
    const Ways from = last_.value_or(to);
    off_ = {turnBetween(to.upperArm, from.upperArm), turnBetween(to.forearm, from.forearm),
            turnBetween(to.bat, from.bat)};
    elapsed_ = 0;
    // (whatever is changed before the contact is over by then)
    constexpr double steepest = 1.9, fastestRadPerSecond = 20; // (steepest: of `leftAt`)
    const double furthest =
        std::max({math::length(off_.upperArm), math::length(off_.forearm), math::length(off_.bat)});
    duration_ = strike && strike->seconds < 0
                    ? std::max(1e-3, std::min(rules.enter, -strike->seconds - .005))
                    : std::max(rules.leave, steepest * furthest / fastestRadPerSecond);
    toContact_ = strike ? -strike->seconds : 0;
    reach_.letGo();
}

/// How she will bend at the contact to come, by where she will be then.
void BatLayer::plan(const biped::Body& body, const BatArcs& arcs, const StrikeRules& rules, const Moment& now,
                    const Strike& strike, const NeutralPose& pose, bool afresh) {
    Placement there = now.at;
    there.spinRad -= strike.seconds * now.spinDegPerSecond * std::numbers::pi / 180;
    Grasp contact =
        graspOf(body, rules, now, there, pose, waysAt(arcs, strike.aim, 0, strike.side, batSide_));
    contact.firm = 1;
    reach_.plan(body, rules.reach, contact, pose, afresh);
}

/// Out of the ground: the bat keeps its length and the way it goes along the ground, and turns aside.
bool BatLayer::clearGround(const biped::Body& body, const Moment& now, const biped::Solved& solved,
                           Vec3& way) const {
    const rig::AttachmentSpec& bat = *body.held(biped::Side::Right);
    const double unit = body.unitsPerCm(), length = (bat.lengthCm - bat.gripAtCm) * unit;
    const double thick = bat.profile.back().y * unit;
    const Vec3 tip = solved.attachments[0].end;
    const auto ground = now.ground ? (*now.ground)(tip.x, now.box.y) : std::nullopt;
    if (!ground || tip.y + thick <= *ground) {
        return false;
    }
    const double down = std::clamp((*ground - thick - solved.attachments[0].grip.y) / length, -.9, 1.);
    const double y = std::min(way.y, down);
    const double aside = std::abs(way.z) > .02 ? std::copysign(1., way.z) : batSide_;
    way = math::normalized(Vec3{way.x, y, aside * std::sqrt(std::max(0., 1 - way.x * way.x - y * y))});
    return true;
}

void BatLayer::apply(const biped::Body& body, const BatArcs& arcs, const StrikeRules& rules,
                     const Moment& now, NeutralPose& pose) {
    if (drawn_) { // (she may have been turned since: the last pose is where it was in the world)
        drawn_ = facing(*drawn_, drawnYawDeg_, now.at.yawDeg);
    }
    drawnYawDeg_ = now.at.yawDeg;
    const NeutralPose before = pose;
    biped::Solved solved = placed(body, pose, now.at);
    const Ways own = waysOf(solved);
    const double unit = body.unitsPerCm();
    const Vec3 centre{now.at.box.x + pose.centreCm.x * unit, now.at.box.y - pose.centreCm.y * unit, 0};
    const auto joints = [&] {
        return std::array{
            solved.bones[biped::ClavicleR].end - centre, solved.bones[biped::UpperarmR].end - centre,
            solved.bones[biped::ForearmR].end - centre, solved.bones[biped::HandR].end - centre};
    };
    const auto farthest = [&] {
        const auto arm = joints();
        double way = 0;
        for (std::size_t i = 0; i < arm.size(); ++i) {
            way = std::max(way, math::length(arm[i] - arm_[i]));
        }
        return way;
    };
    const double most = fastestCmPerSecond * unit * std::max(now.seconds, shortestFrame);
    const auto keep = [&] {
        drawn_ = pose;
        last_ = waysOf(solved);
        arm_ = joints();
    };
    const std::optional<Strike> strike = now.weight > 0 ? now.strike : std::nullopt;
    if (strike && (!held_ || held_->number != strike->number)) {
        batSide_ = now.batSide;
    }
    elapsed_ += now.seconds;
    settles_.advance(now.seconds);
    const auto held = strike ? std::optional(Held{strike->number, strike->aim}) : std::nullopt;
    const bool changes = held != held_;
    const Vec3 chestFront = math::rotate(solved.bones[biped::Spine3].rotation, Vec3{1, 0, 0});
    const Ways to = strike ? onArc(body, arcs, rules, now, *strike, chestFront, changes) : own;
    if (changes) {
        change(rules, strike, to);
        held_ = held;
    }
    const double left = duration_ > 0 ? leftAt(std::min(1., elapsed_ / duration_)) : 0;
    if (strike) {
        acts_ = true;
    } else if (!acts_ || (left <= 0 && !behind_ && farthest() <= most)) {
        acts_ = false;
        keep();
        return;
    }
    const auto drawn = [&](Vec3 way, Vec3 off, Vec3 ownWay) {
        const Vec3 full = turned(way, off, left);
        return now.weight < 1 ? turned(ownWay, turnBetween(ownWay, full), now.weight) : full;
    };
    Ways ways{drawn(to.upperArm, off_.upperArm, own.upperArm), drawn(to.forearm, off_.forearm, own.forearm),
              drawn(to.bat, off_.bat, own.bat)};
    if (strike && (changes || strike->seconds < tooLate)) {
        plan(body, arcs, rules, now, *strike, before, changes);
    }
    const double leans = [&] {
        if (!strike) {
            return 0.;
        }
        const double t = strike->seconds;
        return t > 0 ? leftAt(t / rules.bodyBack)
                     : math::smoothstep(1 + t / std::clamp(toContact_, shortestFrame, rules.bodyInto));
    }();
    const Reach elbow = reach_;
    // (at the end of a strike the arm comes back to the pose's own, its turn about itself too)
    constexpr double nearly = .25;
    const double laid = strike ? now.weight : behind_ ? 1 : std::min(1., left / nearly);
    const auto reachFor = [&] {
        Grasp grasp = graspOf(body, rules, now, now.at, before, ways);
        grasp.firm = strike ? firmAt(rules, *strike) * now.weight : 0;
        grasp.leans = leans * now.weight;
        grasp.rests = left;
        pose = before;
        reach_ = elbow;
        reach_.apply(body, rules.reach, grasp, pose);
        settles_.apply(pose, now.weight);
        if (laid < 1) {
            pose = between(before, pose, laid);
        }
        solved = placed(body, pose, now.at);
    };
    if (changes) {
        settles_ = {};
        reachFor();
        const bool toContact = strike && strike->seconds < 0;
        settles_.start(body, drawn_.value_or(before), pose, duration_,
                       toContact ? Transition::Pace::InTime : Transition::Pace::Unhurried);
    }
    reachFor();
    // Around the contact the arm is as fast as it is; else it has a limit, as every joint.
    // (a step that is just as far from it as that is outside, however its time was rounded)
    constexpr double rounding = 1e-6;
    const bool contact = strike && std::abs(strike->seconds) < rules.firmBefore - rounding;
    behind_ = false;
    constexpr int byTheWays = 6;
    for (int tries = 0; tries < 2 * byTheWays && drawn_ && !contact; ++tries) {
        const double way = farthest();
        if (way <= most) {
            break;
        }
        behind_ = true;
        if (tries >= byTheWays) { // (the turns of the joints themselves are what goes too fast)
            pose = between(*drawn_, pose, .97 * most / way);
            solved = placed(body, pose, now.at);
            continue;
        }
        const double share = std::min(.9, .97 * most / way);
        const auto heldBack = [&](Vec3 from, Vec3 wanted) {
            return turned(from, turnBetween(from, wanted), share);
        };
        ways = {heldBack(last_->upperArm, ways.upperArm), heldBack(last_->forearm, ways.forearm),
                heldBack(last_->bat, ways.bat)};
        reachFor();
    }
    if (clearGround(body, now, solved, ways.bat)) {
        reachFor();
    }
    keep();
}
} // namespace prkos::layers
