#include "prkos/motion/layers/swingBody.hpp"

#include "limbs.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::layers {
namespace {
using biped::Side;
using detail::along;
using detail::Turned;
using math::Quat;
using math::Vec3;
constexpr double d2r = std::numbers::pi / 180;

struct Name {
    std::string_view key, label;
};
constexpr std::array<Name, aimCount * swingPhaseCount> names{
    {{"flatWindUp", "Straight ahead, wind-up"},
     {"flatContact", "Straight ahead, contact"},
     {"flatFollowThrough", "Straight ahead, follow-through"},
     {"downWindUp", "Aimed down, wind-up"},
     {"downContact", "Aimed down, contact"},
     {"downFollowThrough", "Aimed down, follow-through"},
     {"upWindUp", "Aimed up, wind-up"},
     {"upContact", "Aimed up, contact"},
     {"upFollowThrough", "Aimed up, follow-through"}}};

const Name& nameAt(Aim aim, SwingPhase phase) {
    return names[std::size_t(aim) * swingPhaseCount + std::size_t(phase)];
}

double mixed(double from, double to, double share) {
    return from + (to - from) * share;
}
} // namespace

std::string_view nameOf(Aim aim, SwingPhase phase) {
    return nameAt(aim, phase).key;
}
std::string_view labelOf(Aim aim, SwingPhase phase) {
    return nameAt(aim, phase).label;
}

SwingShapes::SwingShapes() {
    using enum SwingPhase;
    // spine and head, bat arm, free arm, near leg, far leg, bat
    at(Aim::Flat, WindUp) = {108, 126, 98, 150, 118, 10, 28, -8, -75, -25, -112, -165, -130, 210};
    at(Aim::Flat, Contact) = {54, 36, 26, 2, 4, 168, 205, -48, -118, -70, -152, -166, -140, 3};
    at(Aim::Flat, FollowThrough) = {48, 18, 16, -60, -150, 150, 120, -30, -105, -50, -142, -178, -140, -214};
    at(Aim::Down, WindUp) = {106, 132, 100, 110, 100, 60, 80, -105, -178, -150, -128, -205, -170, 170};
    at(Aim::Down, Contact) = {62, 24, 4, -35, -38, 150, 185, -12, -72, -20, -52, -120, -70, -40};
    at(Aim::Down, FollowThrough) = {52, 8, -6, -90, -120, 140, 120, 5, -85, -40, -35, -125, -80, -160};
    at(Aim::Up, WindUp) = {52, 26, 32, 200, 195, 0, 35, 5, -112, -40, -50, -155, -80, 190};
    at(Aim::Up, Contact) = {82, 104, 84, 38, 40, 205, 235, -55, -80, -20, -128, -138, -100, 41};
    at(Aim::Up, FollowThrough) = {94, 116, 92, 110, 140, 215, 240, -62, -92, -30, -122, -142, -100, 190};
}

void SwingBody::follow(const SwingBodyRules& rules, const std::optional<Strike>& strike, double turnedRad,
                       bool faces) {
    if (!strike) {
        shown_.reset();
        return;
    }
    const double t = strike->ready ? -1 : strike->seconds;
    const Shown shown{.number = strike->number,
                      .ready = strike->ready,
                      .aim = strike->aim,
                      .phase = t < rules.contactFrom  ? SwingPhase::WindUp
                               : t < rules.followFrom ? SwingPhase::Contact
                                                      : SwingPhase::FollowThrough};
    const bool past = shown_ && shown_->number == shown.number && t > 0;
    shown_ = shown;
    if (!past) { // (past the contact her body keeps what it had there)
        faces_ = faces;
        turnedRad_ = turnedRad;
    }
}

void SwingBody::apply(const biped::Body& body, const SwingShapes& shapes, const SwingBodyRules& rules,
                      const Laid& how, NeutralPose& pose) const {
    if (!shown_ || how.weight <= 0) {
        return;
    }
    const Shape& given = shapes.at(shown_->aim, shown_->phase);
    const double ahead = std::cos(turnedRad_), toward = faces_ ? ahead : -ahead;
    const auto bent = [&](double deg) {
        return 90 + (deg - 90) * (toward < 0 ? toward * rules.back : toward);
    };
    // (a way against the strike, as her body has it: turned over, and mirrored with her back to it)
    const auto limb = [&](double deg) {
        const double turned = deg + turnedRad_ / d2r;
        return faces_ ? turned : 180 - turned;
    };
    Shape shape = how.shape ? *how.shape : given;
    shape.spineLow = bent(given.spineLow);
    shape.spineUp = bent(given.spineUp);
    shape.head = bent(given.head);
    shape.freeArm = limb(given.freeArm);
    shape.freeForearm = limb(given.freeForearm);
    if (how.batArm) {
        shape.batArm = limb(given.batArm);
        shape.batForearm = limb(given.batForearm);
        shape.bat = limb(given.bat);
    }
    if (how.shape) {
        const auto legs = [&](const Shape& to, double share) {
            for (double Shape::* part : {&Shape::nearThigh, &Shape::nearShin, &Shape::nearFoot,
                                         &Shape::farThigh, &Shape::farShin, &Shape::farFoot}) {
                shape.*part = mixed(shape.*part, to.*part, share);
            }
        };
        const bool keeps = how.state == State::Cartwheel || !inAir(how.state);
        if (!keeps && toward > 0) {
            legs(given, toward);
        } else if (!keeps && how.open && shown_->phase != SwingPhase::WindUp) {
            legs(*how.open, -toward);
        }
        NeutralPose laid = posed(body, shape, how.centreCm);
        laid.curl = pose.curl;
        laid.breath = pose.breath;
        laid.hairBend = pose.hairBend;
        pose = how.weight < 1 ? between(pose, laid, how.weight) : laid;
        return;
    }
    // Over a generator's pose: the torso to its directions with the turn it has, the hips a part of the way
    // over the legs, which stay as they are, and the free arm.
    const bool wall = how.state == State::Wall;
    const double share = wall ? rules.wall : 1;
    NeutralPose laid = pose;
    Turned out(body, pose.local);
    constexpr double hips = .45;
    const Quat rightLeg = out[biped::ThighR], leftLeg = out[biped::ThighL];
    const std::array<std::pair<int, double>, 6> torso{{{biped::Pelvis, mixed(90, shape.spineLow, hips)},
                                                       {biped::Spine1, shape.spineLow},
                                                       {biped::Spine2, (shape.spineLow + shape.spineUp) / 2},
                                                       {biped::Spine3, shape.spineUp},
                                                       {biped::Neck, (shape.spineUp + shape.head) / 2},
                                                       {biped::Head, shape.head}}};
    std::array<Quat, torso.size()> as;
    for (std::size_t i = 0; i < torso.size(); ++i) {
        const auto [bone, deg] = torso[i];
        const Vec3 up = math::rotate(out[bone], {0, 1, 0});
        const double turn = std::remainder(deg - std::atan2(up.y, up.x) / d2r, 360) * share;
        as[i] = math::rotZ(turn * d2r) * out[bone];
    }
    for (std::size_t i = 0; i < torso.size(); ++i) {
        out.set(torso[i].first, as[i]);
    }
    const auto betweenLegs = [&](const Quat& pelvis) {
        return math::rotate(pelvis, (body.bone(biped::ThighR).at + body.bone(biped::ThighL).at) * .5);
    };
    laid.pelvisCm = pose.pelvisCm + betweenLegs(pose.local[biped::Pelvis]) - betweenLegs(out[biped::Pelvis]);
    out.set(biped::ThighR, rightLeg);
    out.set(biped::ThighL, leftLeg);
    for (const biped::Bone bone : {biped::ClavicleR, biped::UpperarmR, biped::ForearmR, biped::HandR,
                                   biped::ClavicleL, biped::UpperarmL, biped::ForearmL, biped::HandL}) {
        out.setLocal(bone, pose.local[std::size_t(bone)]);
    }
    if (!wall) {
        detail::armAlong(out, Side::Left, along(shape.freeArm, shape.armSpread, Side::Left),
                         along(shape.freeForearm, shape.forearmSpread, Side::Left));
    }
    if (const int held = body.heldIndex(Side::Right); how.batArm && held >= 0) {
        detail::armAlong(out, Side::Right, along(shape.batArm, shape.armSpread, Side::Right),
                         along(shape.batForearm, shape.forearmSpread, Side::Right));
        laid.held[std::size_t(held)] = detail::hold(out, along(shape.bat, shape.batSpread, Side::Right));
    }
    laid.local = out.local;
    pose = how.weight < 1 ? between(pose, laid, how.weight) : laid;
}
} // namespace prkos::layers
