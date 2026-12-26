#include "prkos/motion/layers/reach.hpp"

#include "limbs.hpp"
#include "prkos/math/easing.hpp"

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

/// The torso bent forward and turned to bring the bat's shoulder forward, rad, and the body moved, cm.
struct Lean {
    double bend = 0, twist = 0;
    Vec3 shift{};
};

/// What one body's bat arm and torso are, for all the tries.
struct Arm {
    const biped::Body& body;
    const NeutralPose& pose;
    bool legsFree;
    Vec3 across; ///< The axis she bends about: the plane's normal.
    Quat shoulderTurn;
    double upperCm, foreCm;

    Arm(const biped::Body& b, const NeutralPose& p, const Grasp& g)
        : body(b), pose(p), legsFree(g.legsFree),
          across(math::rotate(math::rotY(-g.turnDeg * d2r), Vec3{0, 0, 1})),
          shoulderTurn(math::rotY(g.shoulderDeg * d2r)), upperCm(math::length(b.bone(biped::UpperarmR).to)),
          foreCm(math::length(b.bone(biped::ForearmR).to)) {}

    /// The pose's bones with the torso leant and the shoulder with the arm.
    Turned torso(const Lean& lean, Vec3 upperArm) const {
        Turned out(body, pose.local);
        // (how much of the bend each part has, from the hips up)
        const std::array<double, 4> shares =
            legsFree ? std::array{.3, .5, .75, 1.} : std::array{0., .3, .65, 1.};
        const std::array<double, 4> twists{0, 0, .4, 1};
        const Quat right = out[biped::ThighR], left = out[biped::ThighL];
        const std::array<int, 4> parts{biped::Pelvis, biped::Spine1, biped::Spine2, biped::Spine3};
        std::array<Quat, 4> as;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            as[i] = math::expMap(across * (-lean.bend * shares[i])) * out[parts[i]] *
                    math::rotY(lean.twist * twists[i]);
        }
        for (std::size_t i = 0; i < parts.size(); ++i) {
            out.set(parts[i], as[i]);
        }
        out.set(biped::ThighR, right);
        out.set(biped::ThighL, left);
        for (const Side side : biped::sides) {
            const int clavicle = biped::sided(biped::ClavicleR, side);
            out.setLocal(clavicle,
                         side == Side::Right
                             ? shoulderTurn * detail::clavicleFor(body, side, out[biped::Spine3], upperArm)
                             : pose.local[std::size_t(clavicle)]);
        }
        return out;
    }
    Vec3 shoulder(const Turned& turned, const Lean& lean) const {
        Vec3 at = pose.pelvisCm + lean.shift;
        for (const auto [bone, parent] :
             {std::pair{biped::Spine1, biped::Pelvis}, std::pair{biped::Spine2, biped::Spine1},
              std::pair{biped::Spine3, biped::Spine2}, std::pair{biped::ClavicleR, biped::Spine3},
              std::pair{biped::UpperarmR, biped::ClavicleR}}) {
            at = at + math::rotate(turned[parent], body.bone(bone).at);
        }
        return at;
    }
    Vec3 shoulder(const Lean& lean, Vec3 upperArm) const {
        return shoulder(torso(lean, upperArm), lean);
    }
};

/// The least of bending, turning and moving with which the shoulder is between `least` and `most` from the
/// wrist.
Lean leanFor(const Arm& arm, const ReachRules& rules, Vec3 wrist, Vec3 upperArm, double least, double most,
             int bends, double firm) {
    // (what each does is weighed: a bend is cheaper than a turn, and moving the body the dearest)
    constexpr double bendCheap = 1, twistCheap = .5, shiftCheap = 9;
    Lean lean{.bend = bends * 8 * d2r * firm};
    const double forward = rules.bendForwardDeg * d2r, back = -rules.bendBackDeg * d2r;
    const double twist = rules.twistDeg * d2r;
    for (int i = 0; i < 24; ++i) {
        const Vec3 shoulder = arm.shoulder(lean, upperArm);
        const Vec3 way = wrist - shoulder;
        const double distance = math::length(way);
        const double wrong = distance > most ? distance - most : distance < least ? distance - least : 0;
        if (std::abs(wrong) < .01) {
            break;
        }
        const auto slope = [&](Lean other, double by) {
            return (math::length(wrist - arm.shoulder(other, upperArm)) - distance) / by;
        };
        constexpr double by = .01;
        Lean bent = lean, twisted = lean;
        bent.bend += by;
        twisted.twist += by;
        double onBend = slope(bent, by), onTwist = slope(twisted, by);
        if ((lean.bend >= forward && onBend * wrong < 0) || (lean.bend <= back && onBend * wrong > 0)) {
            onBend = 0;
        }
        if ((lean.twist >= twist && onTwist * wrong < 0) || (lean.twist <= -twist && onTwist * wrong > 0)) {
            onTwist = 0;
        }
        const Vec3 u = way * (1 / std::max(distance, 1e-6));
        const bool moved =
            math::length(lean.shift) >= rules.shiftCm - 1e-9 && math::dot(lean.shift, u) * wrong > 0;
        const double onShift = moved ? 0 : 1;
        const double all =
            onBend * onBend * bendCheap + onTwist * onTwist * twistCheap + onShift * shiftCheap;
        if (all < 1e-9) {
            break;
        }
        const double step = wrong / all;
        lean.bend = std::clamp(lean.bend - step * onBend * bendCheap, back, forward);
        lean.twist = std::clamp(lean.twist - step * onTwist * twistCheap, -twist, twist);
        lean.shift = lean.shift + u * (step * onShift * shiftCheap);
        if (const double far = math::length(lean.shift); far > rules.shiftCm) {
            lean.shift = lean.shift * (rules.shiftCm / far);
        }
    }
    return lean;
}

/// The arm's reach at the contact: almost straight, a little longer than it is.
constexpr double straight = .95, longer = 1.05;

Vec3 batAt(const Arm& arm, const Grasp& g, Vec3 shoulder) {
    return math::lerp(shoulder, g.hubCm, g.firm) + g.upperArm * arm.upperCm +
           g.forearm * (arm.foreCm + handCm);
}
} // namespace

int Reach::betterBend(const biped::Body& body, const ReachRules& rules, const Grasp& g,
                      const NeutralPose& pose) {
    const Arm arm(body, pose, g);
    const Vec3 wrist = g.hubCm + g.upperArm * arm.upperCm + g.forearm * arm.foreCm;
    const double long_ = arm.upperCm + arm.foreCm;
    const auto effort = [&](int bends) {
        const Lean lean = leanFor(arm, rules, wrist, g.upperArm, straight * long_, longer * long_, bends, 1);
        const double distance = math::length(wrist - arm.shoulder(lean, g.upperArm));
        const double missing = std::max(distance - longer * long_, straight * long_ - distance);
        return std::max(0., missing) * 10 + math::length(lean.shift) + std::abs(lean.bend) * 10;
    };
    return effort(-1) < effort(1) ? -1 : 1;
}

void Reach::apply(const biped::Body& body, const ReachRules& rules, const Grasp& g, NeutralPose& pose) {
    const Arm arm(body, pose, g);
    const double full = arm.upperCm + arm.foreCm;
    const double least = math::lerp(0, straight, g.firm) * full, most = math::lerp(1, longer, g.firm) * full;
    const Vec3 grip = batAt(arm, g, arm.shoulder({}, g.upperArm));
    const Vec3 inHand = body.held(Side::Right)->grip;
    Vec3 upper = g.upperArm, fore = g.forearm;
    Lean lean;
    Turned out(body, pose.local);
    double stretch = 1;
    Vec3 elbow = elbow_, held{}, missing{};
    // The hand's turn depends on the forearm's way and the forearm's way on where the hand holds the bat.
    constexpr int rounds = 7;
    for (int round = 0; round < rounds; ++round) {
        const Vec3 wristTurn = [&] {
            Turned hand = out;
            hand.set(biped::ForearmR, detail::boneAlong(fore, math::cross(elbow, fore)));
            detail::hold(hand, g.bat);
            return math::rotate(hand[biped::HandR], inHand);
        }();
        const Vec3 wrist = grip - wristTurn;
        if (g.firm > 0) {
            lean = leanFor(arm, rules, wrist, upper, least, most, g.bends, g.firm);
        }
        out = arm.torso(lean, upper);
        const Vec3 shoulder = arm.shoulder(out, lean);
        const Vec3 way = wrist - shoulder;
        const double distance = std::max(1e-6, math::length(way));
        const Vec3 u = way * (1 / distance);
        stretch = std::clamp(distance / (full * .9999), 1., rules.stretch);
        const double a = arm.upperCm * stretch, b = arm.foreCm * stretch;
        const double d = std::clamp(distance, std::abs(a - b) + 1e-3, a + b);
        const double along = (a * a - b * b + d * d) / (2 * d);
        const double off = std::sqrt(std::max(0., a * a - along * along));
        // The elbow's side is the given upper arm's, and while that says little, what it was.
        const Vec3 said = g.upperArm - u * math::dot(g.upperArm, u);
        const Vec3 was = elbow_ - u * math::dot(elbow_, u);
        constexpr double little = .12;
        const Vec3 mixed = said + was * (little / std::max(1e-6, math::length(was)));
        elbow = math::length(mixed) > 1e-6 ? math::normalized(mixed) : elbow;
        const Vec3 joint = u * along + elbow * off;
        upper = math::normalized(joint);
        fore = math::normalized(u * d - joint);
        const Vec3 hinge = math::normalized(math::cross(elbow, u));
        out.set(biped::UpperarmR, detail::boneAlong(upper, hinge));
        out.set(biped::ForearmR, detail::boneAlong(fore, hinge));
        held = detail::hold(out, g.bat);
        missing = grip - (shoulder + upper * a + fore * b + math::rotate(out[biped::HandR], inHand));
    }
    elbow_ = elbow;
    pose.local = out.local;
    // (what is still missing at the contact she makes up as a whole)
    constexpr double mostMissing = 15;
    missing = missing * (g.firm * std::min(1., mostMissing / std::max(1e-9, math::length(missing))));
    pose.pelvisCm = pose.pelvisCm + lean.shift + missing;
    pose.batArmStretch = stretch;
    if (const int i = body.heldIndex(Side::Right); i >= 0) {
        pose.held[std::size_t(i)] = held;
    }
}
} // namespace prkos::layers
