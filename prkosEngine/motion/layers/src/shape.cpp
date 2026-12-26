#include "prkos/motion/layers/shape.hpp"

#include "prkos/math/quaternion.hpp"
#include "prkos/motion/rig/skeleton.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::layers {
namespace {
using biped::Side;
using math::Quat;
using math::Vec3;
constexpr double d2r = std::numbers::pi / 180;
constexpr double rad(double deg) {
    return deg * d2r;
}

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
                                              {"landing", "Landing"}}};

/// A direction in the plane of play, turned out of it by `spread` toward the side's outside.
Vec3 along(double deg, double spreadDeg, Side side) {
    const double c = std::cos(rad(spreadDeg)), z = std::sin(rad(spreadDeg));
    return {std::cos(rad(deg)) * c, std::sin(rad(deg)) * c, side == Side::Right ? z : -z};
}

/// A limb bone's frame: its -y along `way`, its hinge (z) as near `hinge` as that allows.
Quat boneAlong(Vec3 way, Vec3 hinge) {
    const Vec3 y = way * -1;
    const Vec3 x = math::normalized(math::cross(y, hinge));
    return math::fromBasis(x, y, math::cross(x, y));
}

/// Each bone's rotation in the neutral frame, from its parent on.
class Turned {
public:
    explicit Turned(const biped::Body& body) : body_(body) {}
    void set(biped::Bone bone, Quat world) {
        world_[bone] = world;
        const int parent = body_.bone(bone).parent;
        local[bone] = parent < 0 ? world : math::conjugate(world_[std::size_t(parent)]) * world;
    }
    void setLocal(biped::Bone bone, Quat own) {
        const int parent = body_.bone(bone).parent;
        local[bone] = own;
        world_[bone] = parent < 0 ? own : world_[std::size_t(parent)] * own;
    }
    Quat operator[](biped::Bone bone) const {
        return world_[bone];
    }
    rig::Rotations local{};

private:
    const biped::Body& body_;
    rig::Rotations world_{};
};

/// The shoulder goes up and back with the arm, as `biped::solve` has it.
Quat clavicleFor(const biped::Body& body, Side side, Quat chest, Vec3 arm) {
    const biped::Bone clavicle = biped::sided(biped::ClavicleR, side);
    if (!body.spec().rhythm) {
        return {};
    }
    const biped::ShoulderRhythm& rhythm = *body.spec().rhythm;
    const Vec3 own = math::rotate(math::conjugate(chest), arm);
    const double raised = std::acos(std::clamp(-own.y, -1., 1.)) / d2r;
    const double share = std::clamp((raised - rhythm.startDeg) / (rhythm.endDeg - rhythm.startDeg), 0., 1.);
    return rig::paramsToQuat(body.bone(clavicle),
                             {rhythm.elevationDeg * share, -rhythm.retractionDeg * share, 0});
}

void arm(const biped::Body& body, Turned& out, Side side, Vec3 upper, Vec3 lower) {
    const biped::Bone clavicle = biped::sided(biped::ClavicleR, side);
    out.setLocal(clavicle, clavicleFor(body, side, out[biped::Spine3], upper));
    // The hinge stands across both bones, the forearm bent forward about it. With the arm straight it is
    // where it hangs.
    const Vec3 across = math::cross(upper, lower);
    const Vec3 hinge = math::length(across) > .08 ? math::normalized(across) : Vec3{0, 0, 1};
    out.set(biped::sided(biped::UpperarmR, side), boneAlong(upper, hinge));
    out.set(biped::sided(biped::ForearmR, side), boneAlong(lower, hinge));
}

/// The forearm turned about itself until the bat lies in the plane the wrist bends it in, the wrist as far
/// as it goes toward it, and the rest in the fingers.
Vec3 hold(const biped::Body& body, Turned& out, Vec3 bat) {
    const rig::AttachmentSpec& held = *body.held(Side::Right);
    const Quat elbow = out[biped::ForearmR];
    const Vec3 y = math::rotate(elbow, {0, 1, 0});
    const Vec3 side = bat - y * math::dot(bat, y);
    if (math::length(side) > .2) {
        const Vec3 x = math::normalized(side);
        out.set(biped::ForearmR, math::fromBasis(x, y, math::cross(x, y)));
    }
    const Vec3 own = math::rotate(math::conjugate(out[biped::ForearmR]), bat);
    const double wanted = std::atan2(own.y, own.x) - std::atan2(held.direction.y, held.direction.x);
    out.setLocal(biped::HandR, math::rotZ(std::clamp(wanted, rad(-30), rad(20))));
    return math::rotate(math::conjugate(out[biped::HandR]), bat);
}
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
    (*this)[ShapeName::Cartwheel] = {90, 90, 90, 140, 135, 40, 45, -52, -58, -15, -128, -130, -165, 130};
    (*this)[ShapeName::Tuck] = {62, 25, 0, 235, 205, -55, 15, 38, -112, -80, 28, -122, -90, 165};
    (*this)[ShapeName::Roll] = (*this)[ShapeName::Tuck];
    (*this)[ShapeName::Roll].batSpread = 70;
    (*this)[ShapeName::Landing] = {58, 42, 48, 205, 190, -10, 30, -8, -108, 0, -62, -152, -45, 150};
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

NeutralPose posed(const biped::Body& body, const Shape& s, double centreCm) {
    Turned out(body);
    const auto upright = [](double deg) { return math::rotZ((deg - 90) * d2r); };
    // The hips go a third of the bend further than the low spine, against the upper.
    out.set(biped::Pelvis, upright(s.spineLow + (s.spineLow - s.spineUp) / 3));
    out.set(biped::Spine1, upright(s.spineLow));
    out.set(biped::Spine2, upright((s.spineLow + s.spineUp) / 2));
    out.set(biped::Spine3, upright(s.spineUp));
    out.set(biped::Neck, upright((s.spineUp + s.head) / 2));
    out.set(biped::Head, upright(s.head));
    arm(body, out, Side::Right, along(s.batArm, s.armSpread, Side::Right),
        along(s.batForearm, s.forearmSpread, Side::Right));
    arm(body, out, Side::Left, along(s.freeArm, s.armSpread, Side::Left),
        along(s.freeForearm, s.forearmSpread, Side::Left));
    out.setLocal(biped::HandL, rig::paramsToQuat(body.bone(biped::HandL), {-16, -5, 0}));
    for (const Side side : biped::sides) {
        const bool near = side == Side::Right;
        const Quat aside = math::rotX(rad(near ? -s.legSpread : s.legSpread));
        const auto leg = [&](double deg) { return math::rotZ((deg + 90) * d2r) * aside; };
        out.set(biped::sided(biped::ThighR, side), leg(near ? s.nearThigh : s.farThigh));
        out.set(biped::sided(biped::ShankR, side), leg(near ? s.nearShin : s.farShin));
        const Quat foot = math::rotZ((near ? s.nearFoot : s.farFoot) * d2r) * aside;
        out.set(biped::sided(biped::FootR, side), foot);
        out.set(biped::sided(biped::ToesR, side), foot);
    }
    NeutralPose pose;
    if (const int held = body.heldIndex(Side::Right); held >= 0) {
        pose.held[std::size_t(held)] = hold(body, out, along(s.bat, s.batSpread, Side::Right));
    }
    pose.local = out.local;
    const math::Vec3 mass = centreOfMassCm(body, pose);
    pose.centreCm = {0, centreCm, 0};
    pose.pelvisCm = {pose.centreCm.x - mass.x, pose.centreCm.y - mass.y, 0};
    return pose;
}
} // namespace prkos::layers
