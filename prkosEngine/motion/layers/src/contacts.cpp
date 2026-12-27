#include "prkos/motion/layers/contacts.hpp"

#include "limbs.hpp"
#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace prkos::layers {
namespace {
using biped::Side;
using detail::Turned;
using math::Quat;
using math::Vec3;
constexpr double d2r = std::numbers::pi / 180;
constexpr double jumpsCmPerSecond = 1800;   ///< A place that goes faster is another one,
constexpr double fastestCmPerSecond = 1700; ///< to which a limb goes about as fast as this
constexpr double roundCmPerSecond = 1100;   ///< or, joint by joint, as this: that is no straight way;
constexpr double steepest = 1.9;            ///< at the steepest place of `leftAt`.
constexpr double arrivesCmPerSecond = 100;  ///< A hand slower than this on its hold has arrived.
constexpr double shortestFrame = 1. / 240;

/// What is left of a way after a share of its time, as in `Transition`.
double leftAt(double u) {
    const double v = 1 - std::clamp(u, 0., 1.);
    return v * v * v * (1 + 3 * u + 6 * u * u);
}

/// The bones of a limb, from the hip or the shoulder on.
struct Chain {
    int upper, lower, end;
    int last;     ///< Goes along with the end as the generators have it: the toes; none for the arm.
    double bends; ///< 1 forward, as a knee; -1 back, as an elbow.
};
constexpr std::array<Chain, Contacts::limbCount> chains{
    {{biped::ThighR, biped::ShankR, biped::FootR, biped::ToesR, 1},
     {biped::ThighL, biped::ShankL, biped::FootL, biped::ToesL, 1},
     {biped::UpperarmL, biped::ForearmL, biped::HandL, -1, -1},
     {biped::UpperarmR, biped::ForearmR, biped::HandR, -1, -1}}};

/// The arm the generators have on the wall or the ground, if this limb is one and may hold.
const animator::Frame::Support::Arm* armOf(std::size_t limb, State state,
                                           const animator::Frame::Support& support, bool strikes) {
    const bool bats = limb == Contacts::BatArm;
    const bool freeHand = !bats && (state == State::Wall || state == State::Ledge);
    if (limb < Contacts::FreeArm || !(state == State::Slope || freeHand) || (bats && strikes)) {
        return nullptr;
    }
    const auto& arm = support.arms[biped::index(bats ? Side::Right : Side::Left)];
    return arm ? &*arm : nullptr;
}

Vec3 hingeOf(const rig::BoneState& upper) {
    return math::rotate(upper.rotation, {0, 0, 1});
}

/// The limb's three bones as the generators have them at their place.
std::array<rig::BoneState, 3> placeOf(const Contacts::Moment& now, std::size_t limb) {
    if (const auto* arm = armOf(limb, now.state, now.support, now.strikes)) {
        return arm->bones;
    }
    const Chain& chain = chains[limb];
    const auto& bones = now.generated.bones;
    return {bones[std::size_t(chain.upper)], bones[std::size_t(chain.lower)], bones[std::size_t(chain.end)]};
}

/// `from` turned toward `to` by a share of the angle between them.
Vec3 toward(Vec3 from, Vec3 to, double share) {
    const Vec3 across = math::cross(from, to);
    const double sine = math::length(across);
    return sine < 1e-6 ? from
                       : math::rotate(math::axisAngle(across * (1 / sine),
                                                      share * std::atan2(sine, math::dot(from, to))),
                                      from);
}

/// The turn of a bone about itself against the one its hinge alone gives it.
Quat ownTurn(const rig::BoneState& bone, Vec3 hinge) {
    return math::conjugate(detail::boneAlong(math::normalized(bone.end - bone.start), hinge)) * bone.rotation;
}

Quat parentTurn(const biped::Body& body, const biped::Solved& solved, const Chain& chain) {
    return solved.bones[std::size_t(body.bone(biped::Bone(chain.upper)).parent)].rotation;
}

/// The height of the ground at x. (Looked for from whole units: a probe finds it a little elsewhere from
/// every start, and a foot that stands would tremble while the box goes on.)
double groundAt(const std::optional<biped::GroundQuery>& ground, double x, double nearY) {
    return ground ? (*ground)(x, std::round(nearY)).value_or(std::numeric_limits<double>::max()) : nearY;
}

/// Where the ground under a limb is looked for from: her box - but up a steep slope her feet are so far over
/// what is under her middle that a thin one ends between them.
double nearOf(const Contacts::Moment& now, Vec3 limb) {
    return now.state == State::Slope ? limb.y : now.box.y;
}

/// A foot's heel, ball and tip, world.
template <class End>
std::array<Vec3, 3> soleOf(const biped::Body& body, Side side, const End& foot, const Quat& toes) {
    const Vec3 joint = body.bone(biped::sided(biped::FootR, side)).to;
    const auto at = [&](biped::Point point) {
        const Vec3 own = body.skeleton().points()[std::size_t(biped::sided(point, side))].offset;
        return foot.at +
               math::rotate(foot.turn, point == biped::HeelR ? own - joint : math::rotate(toes, own)) *
                   body.unitsPerCm();
    };
    return {at(biped::HeelR), at(biped::BallR), at(biped::TipR)};
}

/// How far a foot is in the ground, world units; negative above it.
template <class End>
double depthOf(const biped::Body& body, Side side, const End& foot, const Quat& toes,
               const std::optional<biped::GroundQuery>& ground, double nearY) {
    double most = -std::numeric_limits<double>::max();
    for (const Vec3& at : soleOf(body, side, foot, toes)) {
        most = std::max(most, at.y - groundAt(ground, at.x, nearY));
    }
    return most;
}

/// A foot that stands is on the ground, neither in it nor over it; a flat one lies along it.
template <class End>
void toGround(const biped::Body& body, Side side, bool lies, const Quat& toes,
              const std::optional<biped::GroundQuery>& ground, double nearY, double share, End& foot) {
    constexpr double mostTilt = 30 * d2r, mostCm = 40;
    const double unit = body.unitsPerCm();
    if (lies) {
        const auto [heel, ball, tip] = soleOf(body, side, foot, {});
        const Vec3 sole{ball.x - heel.x, 0, ball.z - heel.z};
        const double length = math::length(sole);
        const auto along = [&](double part) { return groundAt(ground, heel.x + sole.x * part, nearY); };
        const double rise = along(0) - along(1);
        // (across an edge it lies level, on the higher side)
        const bool edge = std::abs(along(.25) - along(.75) - rise / 2) > .3 * std::max(1., std::abs(rise));
        if (length > 1e-6 && std::abs(rise) < 2 * length) {
            const double slope = edge ? 0 : std::clamp(std::atan2(rise, length), -mostTilt, mostTilt);
            const double pitch = std::atan2(heel.y - ball.y, length);
            const Vec3 across = math::cross(sole, {0, -1, 0}) * (1 / length);
            foot.turn = math::normalized(math::axisAngle(across, (slope - pitch) * share) * foot.turn);
        }
    }
    const double deep = depthOf(body, side, foot, toes, ground, nearY);
    if (std::abs(deep) < mostCm * unit) {
        foot.at.y -= deep > 0 ? deep : deep * share;
    }
}

/// One end of a limb turned about a joint until the limb is long enough for the other: the heel up over the
/// tip of the foot, or a shoulder after its hand; the turn that takes, about the axis `across`. (Where that
/// hardly brings it nearer, what is little too far turns it little.)
Quat reachedBy(Vec3 other, Vec3& end, Vec3 joint, Vec3 across, double longest, double mostRad,
               double radPerUnit) {
    const Vec3 arm = end - joint;
    const auto after = [&](double rad) { return joint + math::rotate(math::axisAngle(across, rad), arm); };
    const double tooFar = math::length(end - other) - longest;
    if (tooFar <= 0) {
        return {};
    }
    double low = 0, high = std::min(mostRad, tooFar * radPerUnit);
    if (math::length(after(high) - other) < longest) {
        for (int i = 0; i < 16; ++i) {
            const double middle = (low + high) / 2;
            (math::length(after(middle) - other) > longest ? low : high) = middle;
        }
    }
    end = after(high);
    return math::axisAngle(across, high);
}
constexpr double reachesDegPerCm = 8;

/// A limb's length, stretched as far as it goes; world units.
double longestOf(const biped::Body& body, const Chain& chain) {
    return (math::length(body.bone(biped::Bone(chain.upper)).to) +
            math::length(body.bone(biped::Bone(chain.lower)).to)) *
           body.unitsPerCm() * (1 - 1e-6);
}

/// A shoulder goes after a hand that holds farther away than the arm is long.
void shoulderAfter(const biped::Body& body, const Chain& chain, Vec3 wrist, biped::Solved& own) {
    constexpr double mostDeg = 20;
    const int clavicle = body.bone(biped::Bone(chain.upper)).parent;
    rig::BoneState& bone = own.bones[std::size_t(clavicle)];
    Vec3& shoulder = own.bones[std::size_t(chain.upper)].start;
    const Vec3 across = math::cross(shoulder - bone.start, wrist - shoulder);
    if (const double sine = math::length(across); sine > 1e-6) {
        const Quat turn = reachedBy(wrist, shoulder, bone.start, across * (1 / sine), longestOf(body, chain),
                                    mostDeg * d2r, reachesDegPerCm * d2r / body.unitsPerCm());
        bone.rotation = math::normalized(turn * bone.rotation);
    }
}

/// A limb's end and its toes, moved off their place.
template <class End>
void shift(const biped::Body& body, const Contacts::Shift& by, const Chain& chain, End& end, Quat& toes) {
    const double unit = body.unitsPerCm();
    if (chain.last >= 0 && (by.heelDeg != 0 || by.rollDeg != 0 || by.toesDeg != 0)) {
        const Vec3 toBall = body.bone(biped::Bone(chain.end)).to;
        const Quat roll = math::axisAngle(math::rotate(end.turn, math::normalized(toBall)), by.rollDeg * d2r);
        const Quat edge = roll * end.turn;
        end.turn = math::normalized(math::axisAngle(math::rotate(edge, {0, 0, -1}), by.heelDeg * d2r) * edge);
        // (the toes stay on the ground)
        toes = math::normalized(math::conjugate(end.turn) * edge * toes *
                                math::axisAngle({0, 0, 1}, by.toesDeg * d2r));
    }
    end.at = end.at + by.cm * unit;
}

double dot(const Quat& a, const Quat& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}
/// `from` a share of the way to `to`, the way round that their signs say, be it the long one.
Quat onTheWay(const Quat& from, const Quat& to, double share) {
    const double angle = std::acos(std::clamp(dot(from, to), -1., 1.)), sine = std::sin(angle);
    if (sine < 1e-6) {
        return share < .5 ? from : to;
    }
    const double a = std::sin((1 - share) * angle) / sine, b = std::sin(share * angle) / sine;
    return math::normalized(
        {a * from.x + b * to.x, a * from.y + b * to.y, a * from.z + b * to.z, a * from.w + b * to.w});
}
Quat sameSign(const Quat& of, const Quat& as) {
    return dot(of, as) < 0 ? Quat{-of.x, -of.y, -of.z, -of.w} : of;
}
} // namespace

bool Contacts::settles() const {
    return std::ranges::any_of(held_, [](const Held& held) { return held.on && held.left > 0; });
}

std::bitset<biped::boneCount> Contacts::letGo(State state, const animator::Frame::Support& support,
                                              bool strikes) {
    std::bitset<biped::boneCount> freed;
    for (std::size_t i = 0; i < limbCount; ++i) {
        const bool holds = i < FreeArm ? footHolds(state) : armOf(i, state, support, strikes) != nullptr;
        if (!held_[i].on || (holds && (state == State::Wall || !held_[i].joins()))) {
            continue;
        }
        held_[i].on = false;
        for (const int bone : {chains[i].upper, chains[i].lower, chains[i].end, chains[i].last}) {
            if (bone >= 0) {
                freed.set(std::size_t(bone));
            }
        }
    }
    return freed;
}

/// Where a limb's end is to be: from where the pose has it to its place, in a while; what stands stays.
Contacts::End Contacts::endOf(std::size_t limb, const Moment& now, const ContactRules& rules,
                              const biped::Body& body, const End& own, const End& place, const Quat& toes) {
    Held& held = held_[limb];
    const double unit = body.unitsPerCm(), seconds = std::max(now.seconds, shortestFrame);
    const Vec3 box{now.box.x, now.box.y, 0};
    const Vec3 placeCm = (place.at - box) * (1 / unit), wayCm = (place.at - own.at) * (1 / unit);
    // (a leg that swings on as fast as it did is at no other place)
    const Vec3 expected = held.placeCm + held.speedCm * now.seconds;
    const double most = jumpsCmPerSecond * seconds;
    const bool jumps = !held.joins() && math::length(placeCm - held.placeCm) > most &&
                       math::length(placeCm - expected) > most;
    const bool setsOut = seen_ && (!held.on || jumps);
    if (!held.on) {
        held.taken = 0;
    }
    if (setsOut) {
        held.fromCm = held.on ? held.movedCm : Vec3{};
        held.fromTurn = held.on ? held.turned : Quat{};
        held.setCm = math::length(wayCm - held.fromCm);
        held.byJoints = !held.on && now.state == State::Wall;
        held.duration = held.byJoints
                            ? std::max(rules.wallSeconds, steepest * held.setCm / roundCmPerSecond)
                            : std::max(rules.takesSeconds, steepest * held.setCm / fastestCmPerSecond);
        held.elapsed = 0;
        held.stands = false;
        held.besideCm = {};
    }
    if (now.seconds > 0) {
        held.speedCm = setsOut || !held.on ? Vec3{} : (placeCm - held.placeCm) * (1 / now.seconds);
    }
    // How far what the generators have standing slid since the last moment.
    const Vec3 slidCm = limb < FreeArm ? feet_[limb].slidCm
                        : held.on      ? (place.at - held.place) * (1 / unit)
                                       : Vec3{};
    held.on = true;
    held.place = place.at;
    held.placeCm = placeCm;
    held.elapsed += now.seconds;
    held.left = held.duration > 0 ? leftAt(held.elapsed / held.duration) : 0;
    held.taken = std::max(held.taken - now.seconds / rules.takesSeconds, 1 - held.left);
    const Quat wayTurn = math::normalized(place.turn * math::conjugate(own.turn));
    held.wayTurn = sameSign(wayTurn, setsOut || !seen_ ? held.fromTurn : held.wayTurn);
    if (held.byJoints) { // (its joints go there, see `apply`: its end is at its place from the first)
        held.fromCm = wayCm;
        held.fromTurn = held.wayTurn;
    }
    held.turned = onTheWay(held.wayTurn, held.fromTurn, held.left);
    const Quat turn = math::normalized(held.turned * own.turn);
    // What it is still away from its place.
    const auto* arm = armOf(limb, now.state, now.support, now.strikes);
    const bool stands = limb < FreeArm ? now.support.feetStand[limb] : arm != nullptr && arm->stands;
    held.sinceStood += now.seconds;
    held.liftCm = 0;
    if (held.stands && !stands) {
        held.stands = false;
        held.sinceStood = 0;
    }
    Vec3 beside = (held.fromCm - wayCm) * held.left;
    if (!held.stands) { // (what it was beside its place, made good)
        beside = beside + held.besideCm * leftAt(held.sinceStood / rules.takesSeconds);
    }
    constexpr double nearly = .2; // (the step after a landing may lift off before it has quite arrived)
    if (stands) {
        beside = standing(limb, now, rules, body, place, {place.at + beside * unit, turn}, toes, slidCm);
    } else if (limb < FreeArm && now.state != State::Wall && held.left < nearly && held.goesOn) {
        // (a swing no more sudden than a leg can be)
        const double mostCm = rules.mostChange * 100 * seconds * now.seconds;
        const Vec3 swung = held.endCm + held.endSpeedCm * now.seconds;
        const Vec3 change = placeCm + beside - swung;
        if (const double by = math::length(change); by > mostCm) {
            held.besideCm = beside = swung + change * (mostCm / by) - placeCm;
            held.sinceStood = 0;
        }
    }
    held.movedCm = wayCm + beside;
    const Vec3 endCm = placeCm + beside;
    held.goesOn = !setsOut && now.seconds > 0;
    held.endSpeedCm = held.goesOn ? (endCm - held.endCm) * (1 / now.seconds) : Vec3{};
    held.endCm = endCm;
    return {place.at + beside * unit, turn};
}

/// How far from its place a limb is that the generators have standing, cm: where it came to the ground, or on
/// a step to its place from farther away.
Vec3 Contacts::standing(std::size_t limb, const Moment& now, const ContactRules& rules,
                        const biped::Body& body, const End& place, const End& end, const Quat& toes,
                        Vec3 slidCm) {
    Held& held = held_[limb];
    const bool isLeg = limb < FreeArm;
    const double unit = body.unitsPerCm();
    constexpr double reach = 3; // units, either way
    const double rise = groundAt(now.ground, place.at.x - reach, nearOf(now, place.at)) -
                        groundAt(now.ground, place.at.x + reach, nearOf(now, place.at));
    const bool slopes = std::abs(rise) < 8 * reach; // (else an edge)
    const Vec3 up = math::normalized(Vec3{slopes ? -rise : 0, -2 * reach, 0});
    const Vec3 beside = (end.at - place.at) * (1 / unit);
    const double off = math::dot(beside, up);
    if (held.stands) { // (where the generators' own foot slides, this one does not go along)
        held.besideCm = held.besideCm - (slidCm - up * math::dot(slidCm, up));
        const double far = math::length(held.besideCm);
        if (far <= rules.staysCm) {
            return held.besideCm + up * off;
        }
        // (too far she steps after it; and standing at ease she sets the feet to their places, one by one)
        const bool atEase = isLeg && now.state == State::Idle && held.sinceStood > rules.easeSeconds &&
                            held_[1 - limb].left <= 0;
        const Vec3 from = held.besideCm;
        if (far > rules.dragsCm || atEase) {
            held.stands = false;
            held.fromCm = held.movedCm;
            held.fromTurn = held.turned;
            held.setCm = far;
            held.duration = atEase ? rules.stepSeconds : rules.takesSeconds;
            held.elapsed = 0;
            held.left = 1;
            held.besideCm = {};
        }
        return from + up * off;
    }
    constexpr double touching = 1; // cm
    // (a step ends on the ground; and a hand the generators have standing may still be on its way)
    held.liftCm = std::min(rules.stepsCm, .4 * held.setCm) * 4 * held.left * (1 - held.left);
    const Vec3 along = beside - up * off;
    const bool there =
        isLeg ? held.liftCm < touching && depthOf(body, limb == RightLeg ? Side::Right : Side::Left, end,
                                                  toes, now.ground, nearOf(now, end.at)) > -touching * unit
              : math::length(slidCm) < arrivesCmPerSecond * std::max(now.seconds, shortestFrame);
    if (there && math::length(along) <= rules.staysCm) {
        held.stands = true;
        held.sinceStood = 0;
        held.besideCm = along;
        held.liftCm = 0;
        return beside;
    }
    return isLeg ? beside : beside + up * held.liftCm;
}

/// The limb's bones with its end where it is to be, against their parents.
Contacts::Bones Contacts::reached(const biped::Body& body, const ContactRules& rules, const Moment& now,
                                  std::size_t limb, const biped::Solved& own, End end, Quat toes) const {
    const Chain& chain = chains[limb];
    const auto generated = placeOf(now, limb);
    const Vec3 root = own.bones[std::size_t(chain.upper)].start;
    Vec3 bendsAbout = hingeOf(own.bones[std::size_t(chain.upper)]);
    if (now.state == State::Wall && chain.last >= 0) {
        // The slide already supplies a stable hinge. During a catch the incoming knee can still be
        // facing the opposite way and has no unique shorter turn to the wall's hinge.
        bendsAbout = hingeOf(generated[0]);
    } else if (chain.last >= 0) {
        // The knee goes with the foot more than with the hip. An ankle hardly turns.
        constexpr double withFoot = .7;
        bendsAbout = toward(bendsAbout, hingeOf(generated[0]), withFoot * held_[limb].taken);
    }
    const double unit = body.unitsPerCm();
    const double upper = math::length(body.bone(biped::Bone(chain.upper)).to) * unit;
    const double lower = math::length(body.bone(biped::Bone(chain.lower)).to) * unit;
    const double longest = longestOf(body, chain);
    if (chain.last >= 0) { // (from the ball to the ankle)
        const Vec3 tip = end.at;
        end.at = tip - math::rotate(end.turn, body.bone(biped::Bone(chain.end)).to) * unit;
        const Quat up = reachedBy(root, end.at, tip, bendsAbout * -1, longest, rules.heelUpDeg * d2r,
                                  reachesDegPerCm * d2r / unit);
        const Quat flat = end.turn;
        end.turn = up * flat;
        toes = math::conjugate(end.turn) * flat * toes; // (they stay as they were on the ground)
    }
    // The two bones: in the plane the hinge stands across, the knee before the line, the elbow behind.
    const Vec3 way = end.at - root;
    const double far = math::length(way);
    const double distance = std::clamp(far, std::abs(upper - lower) + 1e-6, longest);
    const Vec3 along = way * (1 / std::max(far, 1e-9));
    const Vec3 pole = math::normalized(math::cross(bendsAbout, along)) * chain.bends;
    const double toFoot = (upper * upper - lower * lower + distance * distance) / (2 * distance);
    const Vec3 joint = along * toFoot + pole * std::sqrt(std::max(0., upper * upper - toFoot * toFoot));
    const Vec3 across = math::cross(along, pole) * chain.bends;
    const Quat lowerTurn = ownTurn(generated[1], hingeOf(generated[0]));
    const Quat first = detail::boneAlong(math::normalized(joint), across);
    Quat second = detail::boneAlong(math::normalized(along * distance - joint), across) * lowerTurn;
    if (chain.last < 0) { // (a hand does not turn about itself: the forearm does)
        const Vec3 axis = body.bone(biped::Bone(chain.end)).unitAxis;
        second = second * math::swingTwist(math::conjugate(second) * end.turn, axis).twist;
    }
    return {math::conjugate(parentTurn(body, own, chain)) * first, math::conjugate(first) * second,
            math::conjugate(second) * end.turn, toes};
}

void Contacts::place(const biped::Body& body, const Moment& now) {
    for (const Side side : biped::sides) {
        Foot& foot = feet_[biped::index(side)];
        const rig::BoneState& bone = now.generated.bones[biped::sided(biped::FootR, side)];
        foot.end = {bone.end, bone.rotation};
        foot.toes = now.generated.bones[biped::sided(biped::ToesR, side)].local;
        if (now.state == State::Wall) {
            foot.grounded = 0;
            continue;
        }
        constexpr double takes = .05;
        const bool stands = now.support.feetStand[biped::index(side)];
        foot.grounded = std::clamp(foot.grounded + (stands ? 1 : -1) * now.seconds / takes, 0., 1.);
        if (footHolds(now.state)) {
            toGround(body, side, now.state == State::Idle, foot.toes, now.ground, nearOf(now, foot.end.at),
                     foot.grounded, foot.end);
        }
        // (what turns about a point does not slide: the one that moved the least of those on the ground)
        foot.slidCm = {};
        const auto was = foot.sole;
        foot.sole.reset();
        if (stands) {
            const double unit = body.unitsPerCm(), near = .5 * unit;
            foot.sole = soleOf(body, side, foot.end, foot.toes);
            double least = std::numeric_limits<double>::max();
            for (std::size_t i = 0; i < foot.sole->size() && was; ++i) {
                const Vec3 at = (*foot.sole)[i], moved = at - (*was)[i];
                if (const double far = math::length(moved);
                    far < least && at.y > groundAt(now.ground, at.x, nearOf(now, at)) - near) {
                    least = far;
                    foot.slidCm = moved * (1 / unit);
                }
            }
        }
    }
}

Vec3 Contacts::ankleAt(const biped::Body& body, Side side) const {
    const End& foot = feet_[biped::index(side)].end;
    return foot.at -
           math::rotate(foot.turn, body.bone(biped::sided(biped::FootR, side)).to) * body.unitsPerCm();
}

void Contacts::apply(const biped::Body& body, const ContactRules& rules, const Moment& now,
                     const Placement& at, NeutralPose& pose) {
    biped::Solved own = placed(body, pose, at);
    letGo(now.state, now.support, now.strikes);
    for (std::size_t i = 0; i < limbCount; ++i) {
        const Chain& chain = chains[i];
        Held& held = held_[i];
        const std::array<int, 4> bones{chain.upper, chain.lower, chain.end, chain.last};
        Bones turns, before;
        for (std::size_t k = 0; k < bones.size(); ++k) {
            before[k] = bones[k] < 0 ? Quat{} : pose.local[std::size_t(bones[k])];
        }
        turns = before;
        const bool isLeg = i < FreeArm;
        const bool holds =
            now.weight > 0 &&
            (isLeg ? footHolds(now.state) : armOf(i, now.state, now.support, now.strikes) != nullptr);
        if (holds) {
            const auto endAt = [isLeg](const rig::BoneState& bone) {
                return End{isLeg ? bone.end : bone.start, bone.rotation};
            };
            End place = isLeg ? feet_[i].end : endAt(placeOf(now, i)[2]);
            Quat flat = isLeg ? feet_[i].toes : Quat{};
            shift(body, now.shifts[i], chain, place, flat);
            End end = endOf(i, now, rules, body, endAt(own.bones[std::size_t(chain.end)]), place, flat);
            const Quat toes = chain.last < 0
                                  ? Quat{}
                                  : math::slerp(own.bones[std::size_t(chain.last)].local, flat, held.taken);
            if (isLeg && held.left > 0 && now.state != State::Wall) { // (over the ground, not through)
                const Side side = i == RightLeg ? Side::Right : Side::Left;
                const double usual =
                    std::max(0., depthOf(body, side, place, flat, now.ground, nearOf(now, place.at)));
                end.at.y -= std::max(0., depthOf(body, side, end, toes, now.ground, nearOf(now, end.at)) -
                                             usual + held.liftCm * body.unitsPerCm());
            }
            if (!isLeg) {
                const auto clavicle = std::size_t(body.bone(biped::Bone(chain.upper)).parent);
                const Quat was = own.bones[clavicle].rotation;
                shoulderAfter(body, chain, end.at, own);
                Quat& local = pose.local[clavicle];
                local = math::slerp(
                    local, math::normalized(local * math::conjugate(was) * own.bones[clavicle].rotation),
                    now.weight * (held.joins() ? 1 - held.left : 1));
            }
            turns = reached(body, rules, now, i, own, end, toes);
            for (std::size_t k = 0; k < turns.size() && held.joins(); ++k) {
                Quat& way = held.ways[k];
                way = sameSign(math::normalized(turns[k] * math::conjugate(before[k])),
                               held.elapsed > now.seconds ? way : Quat{});
                turns[k] = math::normalized(onTheWay(way, {}, held.left) * before[k]);
            }
            for (std::size_t k = 0; k < turns.size() && now.weight < 1; ++k) {
                turns[k] = math::slerp(before[k], turns[k], now.weight);
            }
        } else {
            held.on = false;
        }
        for (std::size_t k = 0; k < bones.size() && holds; ++k) {
            if (bones[k] >= 0) {
                pose.local[std::size_t(bones[k])] = turns[k];
            }
        }
    }
    seen_ = true;
}
} // namespace prkos::layers
