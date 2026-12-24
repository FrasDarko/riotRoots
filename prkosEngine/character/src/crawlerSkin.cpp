#include "prkos/character/crawlerSkin.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>

namespace prkos::character {
namespace {
using math::Affine;
using math::Vec3;
constexpr double pi = std::numbers::pi;
constexpr double unitsPerCm = 0.25; ///< The crawler's world units (4 cm) per centimetre.
constexpr double unitsPerMetre = 25;

enum Part : std::size_t { HipPart, FemurPart, TibiaPart, FootPart, ClawForePart, ClawAftPart, ClawMidPart };

// A unit vector, or `otherwise` when it has no length.
Vec3 unitOr(Vec3 v, Vec3 otherwise) {
    const double l = math::length(v);
    return l > 1e-9 ? v * (1 / l) : otherwise;
}

// Any unit vector at right angles to unit `x`.
Vec3 acrossOf(Vec3 x) {
    const Vec3 other = std::abs(x.z) < 0.9 ? Vec3{0, 0, 1} : Vec3{1, 0, 0};
    return math::normalized(math::cross(other, x));
}

// Axes with x along unit `x` and y as near `towardY` as is at right angles to it.
Affine axesOf(Vec3 x, Vec3 towardY) {
    const Vec3 y = unitOr(towardY - x * math::dot(x, towardY), acrossOf(x));
    return {x, y, math::cross(x, y), {}};
}

Affine about(Vec3 pivot, const Affine& turn) {
    return Affine::translation(pivot) * turn * Affine::translation(pivot * -1);
}
} // namespace

std::vector<int> CrawlerSkin::shadowJoints() const {
    std::vector<int> owners(links_.size(), -1);
    for (std::size_t j = 0; j < links_.size(); ++j) {
        const auto role = links_[j].role;
        if (role == Role::Body || role == Role::Hip || role == Role::Femur || role == Role::Tibia ||
            role == Role::Foot) {
            owners[j] = int(j);
        }
    }
    return owners;
}

CrawlerSkin::CrawlerSkin(std::shared_ptr<const model::Model> model, const crawler::Rig& rig,
                         const figures::CrawlerLook& look)
    : model_(std::move(model)), rig_(rig), glow_(look.glow) {
    const model::Model& m = *model_;
    if (m.findJoint("body") < 0) {
        throw std::runtime_error("character: the model '" + m.name + "' has no joint named body");
    }
    // The model's space (glTF metres, the claws' contacts on Y = 0) to the world's at the neutral stance:
    // the body's centre at the origin, x right, y down, z away (units).
    const double lift = rig_.rideHeightCm / 100;
    modelToRest_ = Affine{
        {0, 0, unitsPerMetre}, {0, -unitsPerMetre, 0}, {unitsPerMetre, 0, 0}, {0, lift * unitsPerMetre, 0}};
    const crawler::Pose rest = crawler::neutralPose(rig_);
    bodyRest_ = bodyFrame(rest);
    for (std::size_t i = 0; i < crawler::legCount; ++i) {
        legsRest_[i] = legFrames(rest, i);
    }

    const std::vector<figures::Spinner> spinners = figures::crawlerSpinners(rig_, look);
    constexpr std::array<std::pair<const char*, Role>, 7> legParts{{{"hip_", Role::Hip},
                                                                    {"femur_", Role::Femur},
                                                                    {"tibia_", Role::Tibia},
                                                                    {"foot_", Role::Foot},
                                                                    {"clawFore_", Role::ClawFore},
                                                                    {"clawAft_", Role::ClawAft},
                                                                    {"clawMid_", Role::ClawMid}}};
    links_.resize(m.joints.size());
    for (std::size_t j = 0; j < m.joints.size(); ++j) {
        const model::Joint& joint = m.joints[j];
        Link& link = links_[j];
        link.parent = joint.parent;
        link.pivot = joint.bind.t;
        const std::string& name = joint.name;
        // Each closed linkage must sample one instant of the clip, including its drive gears.
        if (name.ends_with(".L") || name.ends_with(".R")) {
            link.eye = name.back() == 'L' ? 0 : 1;
            const auto part = name.substr(0, name.size() - 2);
            if (part == "stalk") {
                link.optic = Optic::Stalk;
            } else if (part == "lamp" && joint.parent >= 0) {
                link.optic = Optic::Lamp;
            } else if (part == "pupil") {
                link.optic = Optic::Pupil;
            } else if (part == "base" || part == "elbow" || part == "piston" || part == "gimbal" ||
                       part == "sleeve") {
                link.optic = Optic::Linkage;
            }
        } else if (name == "wheel_H" || name == "wheel_F" || name == "pinion_H" || name == "pinion_F") {
            link.eye = name.back() == 'H' ? 0 : 1;
            link.optic = name.starts_with("wheel") ? Optic::Wheel : Optic::Pinion;
        }
        if (name == "body") {
            link.role = Role::Body;
        } else if (name == "heart") {
            link.role = Role::Heart;
        } else if (name == "lidFront" || name == "lidRear") {
            link.role = Role::Lid;
        }
        for (const figures::Spinner& s : spinners) {
            if (name == s.joint) {
                link.role = Role::Spin;
                link.axis = s.axis;
                link.turnsPerCycle = s.turnsPerCycle;
                link.turnsPerSecond = s.turnsPerSecond;
            }
        }
        for (std::size_t leg = 0; leg < crawler::legCount; ++leg) {
            for (const auto& [prefix, role] : legParts) {
                if (name == std::string(prefix) + crawler::legName(leg)) {
                    link.role = role;
                    link.leg = static_cast<int>(leg);
                }
            }
        }
    }
    for (std::size_t i = 0; i < antennae_.size(); ++i) {
        const std::string side = i == 0 ? ".L" : ".R";
        antennae_[i] = {m.findJoint("base" + side),   m.findJoint("elbow" + side),
                        m.findJoint("piston" + side), m.findJoint("gimbal" + side),
                        m.findJoint("sleeve" + side), m.findJoint("lamp" + side),
                        m.findJoint("pupil" + side)};
    }
    // Parents before their children, whatever order the file lists them in.
    std::vector<bool> done(links_.size(), false);
    while (order_.size() < links_.size()) {
        const std::size_t before = order_.size();
        for (std::size_t j = 0; j < links_.size(); ++j) {
            const int p = links_[j].parent;
            if (!done[j] && (p < 0 || done[static_cast<std::size_t>(p)])) {
                done[j] = true;
                order_.push_back(static_cast<int>(j));
            }
        }
        if (order_.size() == before) {
            throw std::runtime_error("character: the joints of '" + m.name + "' hang in a loop");
        }
    }
    placed_.resize(links_.size());
}

CrawlerSkin::Frame CrawlerSkin::bodyFrame(const crawler::Pose& pose) const {
    return {pose.position, Affine::rotation(pose.rotation), 1};
}

CrawlerSkin::LegFrames CrawlerSkin::legFrames(const crawler::Pose& pose, std::size_t i) const {
    const crawler::LegPose& l = pose.legs[i];
    const Vec3 up = math::rotate(pose.rotation, {0, 1, 0});
    LegFrames out{};
    // The coxa turns about the body's up; the femur and the tibia bend in the leg's plane (across it the
    // knee's axle: the coxa's way turned level when the leg is straight).
    const Vec3 coxa = unitOr(l.base - l.hip, math::rotate(pose.rotation, rig_.legs[i].direction));
    out[HipPart] = {l.hip, axesOf(coxa, up), 1};
    Vec3 normal = math::cross(l.knee - l.base, l.ankle - l.knee);
    if (math::length(normal) < 1e-9 * (1 + math::dot(l.ankle - l.base, l.ankle - l.base))) {
        normal = math::cross(up, coxa);
    }
    const auto inPlane = [&](Vec3 from, Vec3 to) {
        const Vec3 x = unitOr(to - from, coxa);
        const Vec3 z = unitOr(normal - x * math::dot(x, normal), acrossOf(x));
        return Frame{from, {x, math::cross(z, x), z, {}}, 1};
    };
    out[FemurPart] = inPlane(l.base, l.knee);
    out[TibiaPart] = inPlane(l.knee, l.ankle);

    // The foot along the surface under it (in the picture plane: its normal an, its tangent tn), the claws
    // from under the ankle to their tips - spread along the surface, or curled in as the foot swings - as the
    // prototype draws them.
    const Vec3 an = unitOr({l.contactNormal.x, l.contactNormal.y, 0}, up);
    const Vec3 tn{-an.y, an.x, 0};
    out[FootPart] = {l.foot, {tn, an, math::cross(tn, an), {}}, 1};
    const double ankle = rig_.ankleCm * unitsPerCm;
    const double claw = rig_.radii.clawLengthCm * unitsPerCm;
    const double grip = std::clamp(l.grip, 0.0, 1.0);
    const Vec3 root = l.ankle - an * (0.25 * ankle);
    constexpr std::array<double, 3> spread{1, -1, 0};
    for (std::size_t k = 0; k < 3; ++k) {
        const double e = spread[k];
        const Vec3 tip = l.foot + tn * (e * claw);
        const Vec3 curled = root + tn * (0.3 * e * claw) - an * (0.45 * ankle);
        const Vec3 end = math::lerp(curled, tip, grip);
        const Vec3 x = unitOr(end - root, an * -1);
        // (the claws lie in the picture plane: their z the world's)
        out[ClawForePart + k] = {root, axesOf(x, math::cross({0, 0, 1}, x)), math::length(end - root)};
    }
    return out;
}

Affine CrawlerSkin::moved(const Frame& from, const Frame& to) {
    const Affine stretch = Affine::scaling({to.stretch / from.stretch, 1, 1});
    return Affine::translation(to.origin) * to.axes * stretch * math::inverse(from.axes) *
           Affine::translation(from.origin * -1);
}

void CrawlerSkin::articulate(const Antenna& arm, const crawler::EyePose& eye) const {
    if (arm.base < 0 || arm.elbow < 0 || arm.piston < 0 || arm.gimbal < 0 || arm.sleeve < 0 ||
        (eye.shoulder == 0 && eye.elbow == 0 && eye.extension == 0)) {
        return;
    }
    const auto frame = [&](int index) -> Affine& { return placed_[static_cast<std::size_t>(index)]; };
    const auto pivot = [&](int index) {
        return frame(index).point(links_[static_cast<std::size_t>(index)].pivot);
    };
    // These are the already keyed joints, in the tilted plane of this antenna. Turn the
    // two rigid links in sequence. The wrist folds back so the piston still points up.
    const Vec3 hinge = unitOr(frame(arm.base).x, {0, 0, 1});
    const auto bend = [&](int index, double angle) {
        return about(pivot(index), Affine::rotation(math::axisAngle(hinge, angle)));
    };
    const Affine lower = bend(arm.base, eye.shoulder);
    const Affine upper = lower * bend(arm.elbow, eye.elbow);
    const Affine wrist = upper * bend(arm.piston, -eye.elbow - .51 * eye.shoulder);
    const Vec3 tip = pivot(arm.gimbal);
    const Vec3 axis = wrist.direction(tip - pivot(arm.piston));
    const double length = math::length(axis);
    if (length < 1e-6) {
        return;
    }
    // Leave clearance at the stop and at least 5 mm of overlap between J's 100 mm
    // rod and its 72 mm sleeve throughout the turn.
    const double travel = std::clamp(length + eye.extension, .102, .167) - length;
    const Vec3 slide = axis * (travel / length);
    frame(arm.base) = lower * frame(arm.base);
    frame(arm.elbow) = upper * frame(arm.elbow);
    frame(arm.piston) = wrist * frame(arm.piston);
    frame(arm.sleeve) = Affine::translation(slide) * wrist * frame(arm.sleeve);
    // Translate the levelled head with the sleeve, preserving its independent gaze.
    const Vec3 delta = wrist.point(tip) + slide - tip;
    for (const int index : {arm.gimbal, arm.lamp, arm.pupil}) {
        if (index >= 0) {
            frame(index).t = frame(index).t + delta;
        }
    }
}

double CrawlerSkin::intensity(const crawler::Pose& pose) const {
    return 1 + glow_.pulseDepth * std::sin(2 * pi * glow_.pulseHz * pose.timeSeconds) +
           glow_.run * std::clamp(std::abs(pose.gearRate) / glow_.runCyclesPerSecond, 0.0, 1.0);
}

void CrawlerSkin::pose(const crawler::Pose& pose, SkinPose& out) const {
    out.originM = pose.position * (1 / unitsPerMetre);
    // Each part's move in the world, then to metres from the origin: after the model's own place at rest.
    const Affine toMetres = Affine::scaling({1 / unitsPerMetre, 1 / unitsPerMetre, 1 / unitsPerMetre}) *
                            Affine::translation(pose.position * -1);
    const Affine body = toMetres * moved(bodyRest_, bodyFrame(pose)) * modelToRest_;
    std::array<LegFrames, crawler::legCount> legs{};
    for (std::size_t i = 0; i < crawler::legCount; ++i) {
        legs[i] = legFrames(pose, i);
    }
    // The clock's turns and the eyes' light: the big lens lit going toward the +x end, the small lamp the
    // other way, cross-faded as it turns (here: each lid turned away from its lit eye).
    const double lit = (1 + std::cos(pose.facingDeg * pi / 180)) / 2;
    const double glow = intensity(pose);
    const double facing = std::clamp(-pose.facingDeg / 180.0, 0.0, 1.0);

    const double turn = std::clamp(facing + pose.gaze.turnOffset, 0.0, 1.0);
    for (const int j : order_) {
        const Link& link = links_[static_cast<std::size_t>(j)];
        Affine& placed = placed_[static_cast<std::size_t>(j)];
        const auto leg = [&](Part part) {
            const auto i = static_cast<std::size_t>(link.leg);
            return toMetres * moved(legsRest_[i][part], legs[i][part]) * modelToRest_;
        };
        switch (link.role) {
        case Role::Body:
            placed = body;
            break;
        case Role::Hip:
            placed = leg(HipPart);
            break;
        case Role::Femur:
            placed = leg(FemurPart);
            break;
        case Role::Tibia:
            placed = leg(TibiaPart);
            break;
        case Role::Foot:
            placed = leg(FootPart);
            break;
        case Role::ClawFore:
            placed = leg(ClawForePart);
            break;
        case Role::ClawAft:
            placed = leg(ClawAftPart);
            break;
        case Role::ClawMid:
            placed = leg(ClawMidPart);
            break;
        case Role::Spin: {
            const double turns = link.turnsPerCycle * pose.gearTurns + link.turnsPerSecond * pose.timeSeconds;
            placed = body * about(link.pivot, Affine::rotation(math::axisAngle(link.axis, 2 * pi * turns)));
            break;
        }
        case Role::Heart:
            placed = body * about(link.pivot, Affine::scaling({glow, glow, glow}));
            break;
        case Role::Lid:
            placed = body * about(link.pivot, Affine::rotation(math::axisAngle({1, 0, 0}, pi * (1 - lit))));
            break;
        case Role::Follow: {
            placed = link.parent >= 0 ? placed_[static_cast<std::size_t>(link.parent)] : body;
            // Only auxiliary joints may take keys. The rig always owns the body and feet.
            // Sampling by angle keeps a reversal continuous even halfway through a turn.
            const auto& joint = model_->joints[static_cast<std::size_t>(j)];
            const auto& eye = pose.gaze.eyes[link.eye];
            const double side = link.eye == 0 ? 1 : -1;
            // On J's centre key the two 35 cm arms sit 21 degrees off vertical, in separate
            // planes. Bring their 19 cm brims together in both width and depth, then recoil.
            const double swing = eye.lean + side * pose.gaze.tap * (5.5 * pi / 180);
            if (link.optic == Optic::Stalk || link.optic == Optic::Lamp) {
                const auto arm =
                    math::rotZ(side * std::max(pose.gaze.tap, -.38) * (19.5 * pi / 180)) * math::rotX(swing);
                if (link.optic == Optic::Stalk) {
                    placed = placed * about(link.pivot, Affine::rotation(arm));
                } else {
                    // Level the lamp at the gimbal. Its sibling sleeve stays with the piston.
                    const auto tip = links_[static_cast<std::size_t>(link.parent)].pivot;
                    placed = placed * about(tip, Affine::rotation(math::conjugate(arm)));
                }
            }
            if (!joint.rotations.empty()) {
                const double phase = link.optic == Optic::None ? facing : turn;
                placed = placed * joint.bind * Affine::rotation(joint.rotationAt(phase)) * joint.inverseBind;
            }
            if (link.optic == Optic::Lamp) {
                const auto tilt = math::rotY(eye.yaw) * math::rotX(-eye.pitch);
                const auto tip = links_[static_cast<std::size_t>(link.parent)].pivot;
                placed = placed * about(tip, Affine::rotation(tilt));
            } else if (link.optic == Optic::Pupil) {
                placed = placed * about(link.pivot, Affine::rotation(math::rotY(eye.pupil)));
            } else if (link.optic == Optic::Wheel || link.optic == Optic::Pinion) {
                const double ratio = link.optic == Optic::Wheel ? 1 : -28.0 / 18;
                placed = placed * about(link.pivot, Affine::rotation(math::rotX(swing * ratio)));
            }
            break;
        }
        }
    }
    // Both ends are now known, even when the file lists the sleeve before the piston.
    for (std::size_t i = 0; i < antennae_.size(); ++i) {
        articulate(antennae_[i], pose.gaze.eyes[i]);
    }
    out.palette.resize(placed_.size());
    for (std::size_t j = 0; j < placed_.size(); ++j) {
        out.palette[j] = model::toJointMatrix(placed_[j]);
    }
}

} // namespace prkos::character
