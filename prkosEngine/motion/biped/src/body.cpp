#include "prkos/motion/biped/body.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace prkos::biped {
namespace {
using math::Vec3;
using rig::Axis;
using rig::BoneSpec;
using rig::Dof;
constexpr double d2r = std::numbers::pi / 180;

BoneSpec bone(const char* name, rig::Side side, const char* parent, Vec3 at, Vec3 to, Axis axis, double mass,
              Vec3 com, Dof dof) {
    BoneSpec b;
    b.name = name;
    b.side = side;
    b.parent = parent;
    b.at = at;
    b.to = to;
    b.axis = axis;
    b.mass = mass;
    b.com = com;
    b.dof = dof;
    return b;
}

// What a hand holds, as held in the right hand (hand frame, cm): the handle's axis runs across the palm
// near the metacarpal heads, 2.5 cm palmar, tilted 25 degrees toward the forearm.
std::vector<rig::AttachmentSpec> allItems() {
    rig::AttachmentSpec bat;
    bat.name = "bat";
    bat.bone = "hand_R";
    bat.grip = {1, -7, -2.5};
    bat.direction = {0.906, 0.423, 0};
    bat.lengthCm = 84;
    bat.gripAtCm = 12; // as a batter holds it: the knob shows below the fist
    bat.massKg = 0.9;
    bat.comCm = 56;
    bat.profile = {{0, 1.7}, {3, 1.4}, {30, 1.4}, {56, 3.1}, {84, 3.3}};

    rig::AttachmentSpec bottle; // held by the neck; inertia of a solid cylinder, m (3 r^2 + h^2) / 12
    bottle.name = "bottle";
    bottle.bone = "hand_R";
    bottle.grip = {1, -7, -2.5};
    bottle.direction = {0.906, 0.423, 0};
    bottle.lengthCm = 30;
    bottle.gripAtCm = 23;
    bottle.massKg = 1.0;
    bottle.comCm = 12;
    bottle.inertiaKgM2 = 0.0079;
    bottle.profile = {{0, 3.8}, {17, 4.0}, {21, 1.9}, {30, 1.6}};
    return {bat, bottle};
}

const std::vector<rig::AttachmentSpec>& items() {
    static const std::vector<rig::AttachmentSpec> list = allItems();
    return list;
}

const char* handId(Side hand) {
    return hand == Side::Right ? "hand_R" : "hand_L";
}
} // namespace

BodySpec defaultBodySpec() {
    const rig::Side mid = rig::Side::None;
    const rig::Side right = rig::Side::Right;
    BodySpec d;
    d.statureCm = 175;
    d.massKg = 65;
    d.skeleton.unitsPerCm = 0.25;

    // Joint centres sit between ANSUR II landmark heights predicted at 175 cm; masses and segment centres
    // of mass are de Leva's female fractions on these lengths. Each joint: {swing a, swing b, twist}.
    auto& bones = d.skeleton.bones;
    // The pelvis orients the whole body and has no limits: lean forward, roll right, yaw.
    bones.push_back(bone("pelvis", mid, "", {0, 0, 0}, {-2, 7, 0}, Axis::Y, 8.11, {-1, 8.8, 0},
                         {{Axis::Z, -1, -180, 180}, {Axis::X, 1, -180, 180}, {1, -180, 180}}));
    bones.back().free = true;
    // Spine: flexion, side bend, twist.
    bones.push_back(bone("spine1", mid, "pelvis", {-2, 7, 0}, {0, 10.4, 0}, Axis::Y, 0, {},
                         {{Axis::Z, -1, -35, 45}, {Axis::X, 1, -18, 18}, {1, -5, 5}}));
    bones.push_back(bone("spine2", mid, "spine1", {0, 10.4, 0}, {0, 19.7, 0}, Axis::Y, 9.52, {0, 10.8, 0},
                         {{Axis::Z, -1, -25, 20}, {Axis::X, 1, -15, 15}, {1, -12, 12}}));
    bones.push_back(bone("spine3", mid, "spine2", {0, 19.7, 0}, {0, 21.8, 0}, Axis::Y, 10.04, {0, 10.8, 0},
                         {{Axis::Z, -1, -10, 8}, {Axis::X, 1, -12, 12}, {1, -15, 15}}));
    bones.push_back(bone("neck", mid, "spine3", {0, 21.8, 0}, {2, 9, 0}, Axis::Y, 0, {},
                         {{Axis::Z, -1, -40, 35}, {Axis::X, 1, -20, 20}, {1, -18, 18}}));
    bones.push_back(bone("head", mid, "neck", {2, 9, 0}, {0, 15.3, 0}, Axis::Y, 4.34, {2, 3.5, 0},
                         {{Axis::Z, -1, -25, 25}, {Axis::X, 1, -7, 7}, {1, -42, 42}}));
    // Clavicle: elevation, protraction, rotation.
    bones.push_back(bone("clavicle", right, "spine3", {6, 10.8, 2}, {-5, 1.5, 13.5}, Axis::Z, 0, {},
                         {{Axis::X, -1, -10, 40}, {Axis::Y, 1, -25, 25}, {1, -10, 40}}));
    // Shoulder: flexion, abduction, internal rotation.
    bones.push_back(bone("upperarm", right, "clavicle", {-5, 1.5, 13.5}, {0, -27.7, 0}, Axis::Y, 1.66,
                         {0, -16, 0}, {{Axis::Z, 1, -60, 165}, {Axis::X, -1, -30, 165}, {1, -90, 70}}));
    // Elbow: flexion, pronation.
    bones.push_back(bone("forearm", right, "upperarm", {0, -27.7, 0}, {0, -26.7, 0}, Axis::Y, 0.9,
                         {0, -12.2, 0}, {{Axis::Z, 1, -5, 150}, {Axis::X, -1, 0, 0}, {1, -90, 82}}));
    // Wrist: flexion, radial deviation.
    bones.push_back(bone("hand", right, "forearm", {0, -26.7, 0}, {0, -7.9, 0}, Axis::Y, 0.36, {0, -5.9, 0},
                         {{Axis::X, 1, -70, 80}, {Axis::Z, 1, -30, 20}, {1, 0, 0}}));
    // Hip: flexion, abduction, internal rotation. Extension 25: walking reaches about 23 degrees from
    // standing with the pelvic offset (Moissenet 2019), beyond the passive clinical 18.
    bones.push_back(bone("thigh", right, "pelvis", {0, 0, 8.7}, {0, -43.7, 0}, Axis::Y, 9.61, {0, -15.8, 0},
                         {{Axis::Z, 1, -25, 134}, {Axis::X, -1, -30, 45}, {1, -45, 40}}));
    // Knee: flexion only.
    bones.push_back(bone("shank", right, "thigh", {0, -43.7, 0}, {0, -41.4, 0}, Axis::Y, 3.13, {0, -18.3, 0},
                         {{Axis::Z, -1, -2, 142}, {Axis::X, 1, 0, 0}, {1, 0, 0}}));
    // Ankle: dorsiflexion, toe-out, inversion. Dorsiflexion 30: running mid-stance with the knee flexed
    // (Novacheck 1998).
    bones.push_back(bone("foot", right, "shank", {0, -41.4, 0}, {12.4, -4.7, 0}, Axis::X, 0.84,
                         {4.6, -4.2, 0}, {{Axis::Z, 1, -62, 30}, {Axis::Y, 1, -10, 10}, {1, -15, 30}}));
    // Toes: extension.
    bones.push_back(bone("toes", right, "foot", {12.4, -4.7, 0}, {7.9, -1, 0}, Axis::X, 0, {},
                         {{Axis::Z, 1, -40, 70}, {Axis::Y, 1, 0, 0}, {1, 0, 0}}));

    // Sole contacts and the head's centre.
    d.skeleton.points = {{"heel", "foot", {-6, -6.7, 0}},
                         {"ball", "toes", {0, -2, 0}},
                         {"tip", "toes", {7.9, -2, 0}},
                         {"headCentre", "head", {1.5, 6.5, 0}}};
    d.skeleton.attachments = {*item("bat")};

    d.rhythm = ShoulderRhythm{};
    d.fingers = Fingers{};

    // Torso: hips 37.3 x 24.4, waist 31.7 x 22.2, bust 28.2 x 25.9, acromia 38.5 wide (ANSUR II).
    d.torso = {{Pelvis, -2, -1, 18.65, 12.2},    {Spine1, 0, 7.8, 15.85, 11.1}, {Spine2, 0, 11, 13.6, 10.4},
               {Spine2, 1.5, 17.6, 14.1, 12.95}, {Spine3, 0, 8, 15, 11.5},      {Spine3, -1, 15.3, 19.25, 8}};
    // Head: breadth 14.9, length 19.5; below the brow the cheekbones, the nose tip, the jaw angle, the chin.
    d.head = {{Head, 1.5, 15.3, 1.2, 1.6}, {Head, 1.5, 13.8, 4.6, 6.0}, {Head, 1.5, 10.5, 7.45, 9.75},
              {Head, 2.0, 5.5, 7.2, 9.3},  {Head, 2.8, 2.0, 6.6, 8.2},  {Head, 10.9, 2.6, 0.6, 0.7},
              {Head, 3.5, -2.5, 5.0, 5.8}, {Head, 7.5, -6.0, 2.6, 2.0}};
    d.eyes = {Vec3{9.6, 5.5, 3.2}, Vec3{9.6, 5.5, -3.2}};
    // Feet: heel breadth 7.0, bimalleolar 7.1, foot breadth 9.6 at the ball.
    d.foot = {{FootR, -6, -5.2, 2.4, 1.5},
              {FootR, -4.2, -4.4, 3.5, 2.3},
              {FootR, 2, -2.6, 3.55, 4.1},
              {FootR, 12.4, -5.0, 4.8, 1.7}};
    d.toes = {{ToesR, 0, -0.3, 4.8, 1.7}, {ToesR, 4, -0.9, 4.2, 1.1}, {ToesR, 7.9, -1.4, 2.4, 0.6}};
    // Limb rings from ANSUR II girths as radius = girth / 2 pi.
    d.limbs.upperarm = {{0.02, 5.0, 5.6, 0, 2.4}, {0.45, 4.6, 4.9, 0.4, 0}, {0.92, 3.5, 3.9, 0, 0}};
    d.limbs.forearm = {
        {0.05, 3.7, 4.2, 0, 0}, {0.25, 4.1, 4.4, 0.3, 0}, {0.7, 3.2, 3.0, 0, 0}, {1.0, 2.9, 1.9, 0, 0}};
    d.limbs.hand = {
        {0, 2.9, 1.9, 0, 0}, {0.6, 4.1, 1.6, 0, 0}, {1.0, 4.0, 1.8, 0, 0}, {1.15, 3.8, 2.8, 0, -1.8}};
    d.limbs.thigh = {
        {0, 8.5, 8.0, 0, 0}, {0.15, 10.3, 10.3, -0.5, 0}, {0.55, 8.4, 8.2, 0.3, 0}, {0.95, 6.7, 6.7, 0.5, 0}};
    d.limbs.shank = {
        {0.02, 6.0, 5.8, 0, 0}, {0.3, 6.4, 5.9, -1.5, 0}, {0.75, 4.4, 4.2, -0.5, 0}, {1.0, 3.6, 3.6, 0, 0}};
    d.radii.neck = {6.1, 5.4};
    d.radii.upperarm = {5.1, 4.0};
    d.radii.forearm = {4.4, 2.6};
    d.radii.hand = {2.6, 3.1};
    d.radii.thigh = {10.3, 6.7};
    d.radii.shank = {6.2, 3.6};
    // A mohawk: spikes along the scalp's midline, the sides shaved.
    d.crest = Crest{{1.5, 8}, {9.6, 7.3}, 35, 200, 11, {4.5, 7.5}, 1.4};
    d.soleCm = 1.2;
    return d;
}

const rig::AttachmentSpec* item(std::string_view name) {
    for (const rig::AttachmentSpec& it : items()) {
        if (it.name == name) {
            return &it;
        }
    }
    return nullptr;
}

std::vector<std::string> itemNames() {
    std::vector<std::string> names;
    for (const rig::AttachmentSpec& it : items()) {
        names.push_back(it.name);
    }
    return names;
}

BodySpec release(const BodySpec& spec, Side hand) {
    BodySpec out = spec;
    std::erase_if(out.skeleton.attachments,
                  [&](const rig::AttachmentSpec& a) { return a.bone == handId(hand); });
    return out;
}

BodySpec hold(const BodySpec& spec, std::string_view itemName, Side hand) {
    const rig::AttachmentSpec* it = item(itemName);
    if (it == nullptr) {
        throw std::runtime_error("biped: no item '" + std::string(itemName) + "'");
    }
    BodySpec out = release(spec, hand);
    rig::AttachmentSpec held = *it;
    held.bone = handId(hand);
    held.grip = mirrored(it->grip, hand);
    // An item that changes hands keeps its place among the attachments.
    const auto same = std::find_if(out.skeleton.attachments.begin(), out.skeleton.attachments.end(),
                                   [&](const rig::AttachmentSpec& a) { return a.name == itemName; });
    if (same != out.skeleton.attachments.end()) {
        *same = held;
    } else {
        out.skeleton.attachments.push_back(held);
    }
    return out;
}

Vec3 fingerTip(const BodySpec& spec, Side side, double curl) {
    const Fingers& f = spec.fingers;
    const double m = side == Side::Left ? 1 : -1;
    double y = -7.9;
    double z = 0;
    double a = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        a += f.restDeg[i] * curl * d2r;
        y -= f.lengthCm[i] * std::cos(a);
        z += m * f.lengthCm[i] * std::sin(a);
    }
    return {0, y, z};
}

Body::Body(BodySpec spec) : spec_(std::move(spec)), skeleton_(spec_.skeleton) {
    static constexpr std::array<const char*, boneCount> ids{
        "pelvis",    "spine1", "spine2",  "spine3",  "neck",   "head",   "clavicle_R", "upperarm_R",
        "forearm_R", "hand_R", "thigh_R", "shank_R", "foot_R", "toes_R", "clavicle_L", "upperarm_L",
        "forearm_L", "hand_L", "thigh_L", "shank_L", "foot_L", "toes_L"};
    static constexpr std::array<const char*, pointCount> pointIds{"heel_R", "ball_R", "tip_R", "headCentre",
                                                                  "heel_L", "ball_L", "tip_L"};
    if (skeleton_.boneCount() != boneCount) {
        throw std::runtime_error("biped: a body has " + std::to_string(boneCount) + " bones");
    }
    for (int i = 0; i < boneCount; ++i) {
        if (skeleton_.bone(i).id != ids[static_cast<std::size_t>(i)]) {
            throw std::runtime_error("biped: bone " + std::to_string(i) + " must be '" +
                                     ids[static_cast<std::size_t>(i)] + "', found '" + skeleton_.bone(i).id +
                                     "'");
        }
    }
    if (skeleton_.points().size() != static_cast<std::size_t>(pointCount)) {
        throw std::runtime_error("biped: a body has " + std::to_string(pointCount) + " points");
    }
    for (std::size_t i = 0; i < pointIds.size(); ++i) {
        if (skeleton_.points()[i].id != pointIds[i]) {
            throw std::runtime_error("biped: point " + std::to_string(i) + " must be '" + pointIds[i] + "'");
        }
    }
    for (const Side s : sides) {
        held_[index(s)] = skeleton_.attachmentOn(sided(HandR, s));
    }
}

const rig::AttachmentSpec* Body::held(Side hand) const {
    const int i = held_[index(hand)];
    return i < 0 ? nullptr : &skeleton_.attachments()[static_cast<std::size_t>(i)].spec;
}

} // namespace prkos::biped
