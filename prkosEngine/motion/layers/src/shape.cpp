#include "prkos/motion/layers/shape.hpp"

#include "limbs.hpp"
#include "prkos/math/easing.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace prkos::layers {
namespace {
using biped::Side;
using detail::Turned;
using math::Quat;
using math::Vec3;
constexpr double d2r = std::numbers::pi / 180;
constexpr double rad(double deg) {
    return deg * d2r;
}
using detail::along;

struct Name {
    std::string_view key, label;
};
constexpr std::array<Name, shapeCount> names{{{"rise", "Going up"},
                                              {"middle", "At the top"},
                                              {"reach", "Coming down"},
                                              {"pushOff", "Off a wall"},
                                              {"cartwheel", "Cartwheel"},
                                              {"tuck", "Salto"},
                                              {"roll", "Roll"},
                                              {"landing", "Landing"},
                                              {"leapOff", "Leap: off the wall"},
                                              {"leapStretch", "Leap: stretched out"},
                                              {"leapReach", "Leap: for the next wall"},
                                              {"leapFaced", "Leap: for a wall she faces"}}};
} // namespace

std::string_view nameOf(ShapeName shape) {
    return names[static_cast<std::size_t>(shape)].key;
}
std::string_view labelOf(ShapeName shape) {
    return names[static_cast<std::size_t>(shape)].label;
}

Shapes::Shapes() {
    // spine and head, bat arm, free arm, near leg, far leg, bat
    (*this)[ShapeName::Rise] = {82, 72, 72, 205, 185, 45, 75, 12, -85, -25, -118, -138, -120, 155};
    (*this)[ShapeName::Middle] = {78, 62, 64, 212, 190, 20, 60, 20, -100, -50, -80, -150, -110, 160};
    (*this)[ShapeName::Reach] = {84, 76, 72, 195, 175, 20, 50, -48, -72, 0, -85, -118, -60, 150};
    (*this)[ShapeName::PushOff] = {56, 46, 42, 205, 185, 25, 50, -25, -120, -70, -142, -150, -115, 165};
    // (her chest to the viewer: the right leg is the one behind)
    (*this)[ShapeName::Cartwheel] = {90, 90, 90, 140, 135, 40, 45, -128, -130, -165, -52, -58, -15, 130};
    (*this)[ShapeName::Tuck] = {62, 25, 0, 235, 205, -55, 15, 38, -112, -80, 28, -122, -90, 165};
    (*this)[ShapeName::Roll] = (*this)[ShapeName::Tuck];
    (*this)[ShapeName::Roll].batSpread = 70;
    (*this)[ShapeName::Landing] = {58, 42, 48, 205, 190, -10, 30, -8, -108, 0, -62, -152, -45, 150};
    (*this)[ShapeName::LeapOff] = {54, 44, 52, 212, 196, 42, 36, -126, -138, -98, -145, -153, -112, 152};
    (*this)[ShapeName::LeapStretch] = {84, 88, 84, 232, 226, 74, 80, -82, -94, -48, -106, -114, -72, 178};
    (*this)[ShapeName::LeapReach] = {66, 50, 56, 200, 186, 14, 46, -30, -176, -92, -62, -180, -94, 142};
    (*this)[ShapeName::LeapFaced] = {82, 78, 80, 222, 212, 50, 60, 25, -92, 20, -28, -98, 8, 165};
}

Shape otherSideFirst(const Shape& s) {
    Shape out = s;
    std::swap(out.batArm, out.freeArm);
    std::swap(out.batForearm, out.freeForearm);
    std::swap(out.nearThigh, out.farThigh);
    std::swap(out.nearShin, out.farShin);
    std::swap(out.nearFoot, out.farFoot);
    out.bat = out.batForearm - (s.bat - s.batForearm);
    return out;
}

std::span<const ShapePart> shapeParts() {
    static constexpr std::array<ShapePart, 18> parts{
        {{&Shape::spineLow, "spineLow", "Spine, low"},
         {&Shape::spineUp, "spineUp", "Spine, up"},
         {&Shape::head, "head", "Head"},
         {&Shape::batArm, "batArm", "Bat arm"},
         {&Shape::batForearm, "batForearm", "Bat forearm"},
         {&Shape::freeArm, "freeArm", "Free arm"},
         {&Shape::freeForearm, "freeForearm", "Free forearm"},
         {&Shape::nearThigh, "nearThigh", "Near thigh"},
         {&Shape::nearShin, "nearShin", "Near shin"},
         {&Shape::nearFoot, "nearFoot", "Near foot"},
         {&Shape::farThigh, "farThigh", "Far thigh"},
         {&Shape::farShin, "farShin", "Far shin"},
         {&Shape::farFoot, "farFoot", "Far foot"},
         {&Shape::bat, "bat", "Bat"},
         {&Shape::armSpread, "armSpread", "Arms aside"},
         {&Shape::forearmSpread, "forearmSpread", "Forearms aside"},
         {&Shape::legSpread, "legSpread", "Legs aside"},
         {&Shape::batSpread, "batSpread", "Bat aside"}}};
    return parts;
}

Shape between(const Shape& from, const Shape& to, double share) {
    Shape out = from;
    for (const ShapePart& part : shapeParts()) {
        out.*part.member += (to.*part.member - from.*part.member) * share;
    }
    return out;
}

NeutralPose posed(const biped::Body& body, const Shape& s, double centreCm, const Turn& turn) {
    // Laid out against the plane of play; the neutral frame is turned against it at the end.
    Turned out(body);
    const double hips = turn.bodyDeg + turn.hipsDeg, chest = turn.bodyDeg + turn.chestDeg;
    const auto part = [](double leanDeg, double yawDeg) {
        return math::rotZ(rad(leanDeg - 90)) * math::rotY(rad(yawDeg));
    };
    // The hips go a third of the bend further than the low spine, against the upper.
    out.set(biped::Pelvis, part(s.spineLow + (s.spineLow - s.spineUp) / 3, hips));
    out.set(biped::Spine1, part(s.spineLow, math::lerp(hips, chest, 1. / 3)));
    out.set(biped::Spine2, part((s.spineLow + s.spineUp) / 2, math::lerp(hips, chest, 2. / 3)));
    out.set(biped::Spine3, part(s.spineUp, chest));
    out.set(biped::Neck, part((s.spineUp + s.head) / 2, (chest + turn.headDeg) / 2));
    out.set(biped::Head, part(s.head, turn.headDeg));
    const Vec3 shoulders = math::rotate(math::rotY(rad(chest)), {0, 0, 1});
    detail::armAlong(out, Side::Right, along(s.batArm, s.armSpread, Side::Right),
                     along(s.batForearm, s.forearmSpread, Side::Right), shoulders);
    detail::armAlong(out, Side::Left, along(s.freeArm, s.armSpread, Side::Left),
                     along(s.freeForearm, s.forearmSpread, Side::Left), shoulders);
    for (const Side side : biped::sides) {
        const bool near = side == Side::Right;
        const double thigh = near ? s.nearThigh : s.farThigh, shin = near ? s.nearShin : s.farShin;
        // The knee bends across the two bones; a straight leg is turned as the hips are.
        constexpr double bent = 25;
        const double bends = math::smoothstep(std::abs(std::remainder(shin - thigh, 360)) / bent);
        const Vec3 across = math::rotate(math::rotY(rad(hips)), {0, 0, 1});
        const Vec3 hinge = math::normalized(math::lerp(across, {0, 0, 1}, bends));
        const Quat shank = detail::boneAlong(along(shin, s.legSpread, side), hinge);
        // (the toes go to the knee's side of the shin, wherever that is turned)
        const double ankle = std::abs(std::remainder((near ? s.nearFoot : s.farFoot) - shin, 360));
        const Quat foot = shank * math::rotZ(rad(ankle - 90));
        out.set(biped::sided(biped::ThighR, side), detail::boneAlong(along(thigh, s.legSpread, side), hinge));
        out.set(biped::sided(biped::ShankR, side), shank);
        out.set(biped::sided(biped::FootR, side), foot);
        out.set(biped::sided(biped::ToesR, side), foot);
    }
    NeutralPose pose;
    if (const int held = body.heldIndex(Side::Right); held >= 0) {
        pose.held[std::size_t(held)] = detail::hold(out, along(s.bat, s.batSpread, Side::Right));
    }
    pose.local = out.local;
    pose.local[biped::Pelvis] = math::rotY(rad(-turn.bodyDeg)) * pose.local[biped::Pelvis];
    const math::Vec3 mass = centreOfMassCm(body, pose);
    pose.centreCm = {0, centreCm, 0};
    pose.pelvisCm = pose.centreCm - mass;
    return pose;
}
} // namespace prkos::layers
