#include "prkos/motion/layers/contacts.hpp"

#include "limbs.hpp"
#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <cmath>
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
constexpr double steepest = 1.9;            ///< at the steepest place of `leftAt`.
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
     {biped::UpperarmL, biped::ForearmL, biped::HandL, -1, -1}}};

Vec3 hingeOf(const rig::BoneState& upper) {
    return math::rotate(upper.rotation, {0, 0, 1});
}

/// The limb's three bones as the generators have them at their place.
std::array<rig::BoneState, 3> placeOf(const Contacts::Moment& now, const Chain& chain) {
    if (chain.last < 0) {
        return *now.hand;
    }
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

/// How far a foot is in the ground, world units; 0 above it.
template <class End>
double depthOf(const biped::Body& body, Side side, const End& foot, const Quat& toes,
               const std::optional<biped::GroundQuery>& ground, double nearY) {
    double most = 0;
    const double unit = body.unitsPerCm();
    const Vec3 joint = body.bone(biped::sided(biped::FootR, side)).to;
    for (const biped::Point point : {biped::HeelR, biped::BallR, biped::TipR}) {
        const auto& spec = body.skeleton().points()[std::size_t(biped::sided(point, side))];
        const Vec3 own = point == biped::HeelR ? spec.offset : joint + math::rotate(toes, spec.offset);
        const Vec3 at = foot.at + math::rotate(foot.turn, own) * unit;
        const auto y = ground ? (*ground)(at.x, nearY) : std::optional(nearY);
        most = std::max(most, y ? at.y - *y : 0);
    }
    return most;
}

/// The heel up over the tip of the foot until the leg is long enough: the turn that takes, about the axis
/// `across`.
Quat heelUp(Vec3 hip, Vec3& ankle, Vec3 tip, Vec3 across, double longest, double mostRad) {
    const Vec3 arm = ankle - tip;
    const auto after = [&](double rad) { return tip + math::rotate(math::axisAngle(across, rad), arm); };
    if (math::length(ankle - hip) <= longest) {
        return {};
    }
    double low = 0, high = mostRad;
    if (math::length(after(high) - hip) < longest) {
        for (int i = 0; i < 16; ++i) {
            const double middle = (low + high) / 2;
            (math::length(after(middle) - hip) > longest ? low : high) = middle;
        }
    }
    ankle = after(high);
    return math::axisAngle(across, high);
}

/// A limb's end and its toes, moved off their place.
template <class End>
void shift(const biped::Body& body, const Contacts::Shift& by, const Chain& chain, End& end, Quat& toes) {
    const double unit = body.unitsPerCm();
    if (chain.last >= 0 && (by.heelDeg != 0 || by.rollDeg != 0 || by.toesDeg != 0)) {
        const Vec3 toBall = body.bone(biped::Bone(chain.end)).to;
        const Vec3 ball = end.at + math::rotate(end.turn, toBall) * unit;
        const Quat roll = math::axisAngle(math::rotate(end.turn, math::normalized(toBall)), by.rollDeg * d2r);
        const Quat edge = roll * end.turn;
        end.turn = math::normalized(math::axisAngle(math::rotate(edge, {0, 0, -1}), by.heelDeg * d2r) * edge);
        end.at = ball - math::rotate(end.turn, toBall) * unit;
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

std::bitset<biped::boneCount> Contacts::letGo(State state, bool handHolds) {
    std::bitset<biped::boneCount> freed;
    for (std::size_t i = 0; i < limbCount; ++i) {
        if (!held_[i].on || (i == FreeArm ? state == State::Wall && handHolds : footHolds(state))) {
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

/// Where a limb's end is to be: from where the pose has it to its place, in a while.
Contacts::End Contacts::endOf(Held& held, const Moment& now, const ContactRules& rules, const End& own,
                              const End& place, double unit) const {
    const Vec3 box{now.box.x, now.box.y, 0};
    const Vec3 placeCm = (place.at - box) * (1 / unit), wayCm = (place.at - own.at) * (1 / unit);
    const double most = jumpsCmPerSecond * std::max(now.seconds, shortestFrame);
    const Quat wayTurn = math::normalized(place.turn * math::conjugate(own.turn));
    const bool setsOut = seen_ && (!held.on || math::length(placeCm - held.placeCm) > most);
    if (setsOut) {
        held.fromCm = held.on ? held.movedCm : Vec3{};
        held.fromTurn = held.on ? held.turned : Quat{};
        held.duration =
            std::max(rules.takesSeconds, steepest * math::length(wayCm - held.fromCm) / fastestCmPerSecond);
        held.elapsed = 0;
    }
    held.on = true;
    held.placeCm = placeCm;
    held.elapsed += now.seconds;
    held.left = held.duration > 0 ? leftAt(held.elapsed / held.duration) : 0;
    held.movedCm = math::lerp(wayCm, held.fromCm, held.left);
    held.wayTurn = sameSign(wayTurn, setsOut || !seen_ ? held.fromTurn : held.wayTurn);
    held.turned = onTheWay(held.wayTurn, held.fromTurn, held.left);
    return {own.at + held.movedCm * unit, math::normalized(held.turned * own.turn)};
}

/// The limb's bones with its end where it is to be, against their parents.
Contacts::Bones Contacts::reached(const biped::Body& body, const ContactRules& rules, const Moment& now,
                                  std::size_t limb, const biped::Solved& own, End end, Quat toes) const {
    const Chain& chain = chains[limb];
    const auto generated = placeOf(now, chain);
    const Vec3 root = own.bones[std::size_t(chain.upper)].start;
    Vec3 bendsAbout = hingeOf(own.bones[std::size_t(chain.upper)]);
    if (chain.last >= 0) { // (the knee goes with the foot more than with the hip: an ankle hardly turns)
        constexpr double withFoot = .7;
        bendsAbout = toward(bendsAbout, hingeOf(generated[0]), withFoot * (1 - held_[limb].left));
    }
    const double unit = body.unitsPerCm();
    const double upper = math::length(body.bone(biped::Bone(chain.upper)).to) * unit;
    const double lower = math::length(body.bone(biped::Bone(chain.lower)).to) * unit;
    const double longest = (upper + lower) * (1 - 1e-6);
    if (chain.last >= 0) {
        const Vec3 tip = end.at + math::rotate(end.turn, body.bone(biped::Bone(chain.end)).to) * unit;
        const Quat up = heelUp(root, end.at, tip, bendsAbout * -1, longest, rules.heelUpDeg * d2r);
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

void Contacts::apply(const biped::Body& body, const ContactRules& rules, const Moment& now,
                     const Placement& at, NeutralPose& pose) {
    const biped::Solved own = placed(body, pose, at);
    const double unit = body.unitsPerCm();
    letGo(now.state, now.hand != nullptr);
    for (std::size_t i = 0; i < limbCount; ++i) {
        const Chain& chain = chains[i];
        Held& held = held_[i];
        const std::array<int, 4> bones{chain.upper, chain.lower, chain.end, chain.last};
        Bones turns, before;
        for (std::size_t k = 0; k < bones.size(); ++k) {
            before[k] = bones[k] < 0 ? Quat{} : pose.local[std::size_t(bones[k])];
        }
        turns = before;
        const bool holds =
            now.weight > 0 && (i == FreeArm ? now.state == State::Wall && now.hand : footHolds(now.state));
        if (holds) {
            const auto endAt = [](const rig::BoneState& bone) { return End{bone.start, bone.rotation}; };
            End place = endAt(placeOf(now, chain)[2]);
            Quat flat = chain.last < 0 ? Quat{} : now.generated.bones[std::size_t(chain.last)].local;
            shift(body, now.shifts[i], chain, place, flat);
            End end = endOf(held, now, rules, endAt(own.bones[std::size_t(chain.end)]), place, unit);
            const Quat toes =
                chain.last < 0 ? Quat{}
                               : math::slerp(own.bones[std::size_t(chain.last)].local, flat, 1 - held.left);
            if (i != FreeArm && held.left > 0 && now.state != State::Wall) { // (over the ground, not through)
                const Side side = i == RightLeg ? Side::Right : Side::Left;
                const double usual = depthOf(body, side, place, flat, now.ground, now.box.y);
                end.at.y -= std::max(0., depthOf(body, side, end, toes, now.ground, now.box.y) - usual);
            }
            turns = reached(body, rules, now, i, own, end, toes);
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
