#include "prkos/character/bipedSkin.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>

namespace prkos::character {
namespace {
using math::Quat;
using math::Vec3;
constexpr double d2r = std::numbers::pi / 180;
constexpr std::array<const char*, 5> fingerNames{"thumb", "index", "middle", "ring", "pinky"};
} // namespace

rig::Solved bipedBindPose(const biped::Body& body) {
    rig::Pose pose;
    pose.joints[biped::UpperarmR] = {0, 45, 0};
    pose.joints[biped::UpperarmL] = {0, 45, 0};
    // The plain rig: no shoulder rhythm, no turn toward the viewer, no limits.
    return rig::solve(body.skeleton(), pose, false);
}

BipedSkin::BipedSkin(std::shared_ptr<const model::Model> model, const biped::Body& body,
                     const BindingOptions& options)
    : model_(std::move(model)), binding_(*model_, body.skeleton(), bipedBindPose(body), options) {
    if (binding_.unmatchedBones().size() == static_cast<std::size_t>(biped::boneCount)) {
        throw std::runtime_error("character: the model '" + model_->name + "' has none of the body's joints");
    }
    fingers_ = true;
    for (const biped::Side s : biped::sides) {
        for (std::size_t f = 0; f < fingerNames.size(); ++f) {
            for (std::size_t k = 0; k < 3; ++k) {
                const std::string name = std::string(fingerNames[f]) + std::to_string(k + 1) +
                                         (s == biped::Side::Right ? "_R" : "_L");
                const int joint = model_->findJoint(name);
                finger_[biped::index(s)][f][k] = joint;
                fingers_ = fingers_ && joint >= 0;
            }
        }
    }
    for (int i = 1;; ++i) {
        const int joint = model_->findJoint("crest" + std::to_string(i));
        if (joint < 0) {
            break;
        }
        crest_.push_back(joint);
    }
    extra_.assign(model_->joints.size(), Quat{});
}

void BipedSkin::pose(const biped::Body& body, const biped::Solved& solved, SkinPose& out) const {
    std::fill(extra_.begin(), extra_.end(), Quat{});
    if (fingers_) {
        const std::array<double, 3>& rest = body.spec().fingers.restDeg;
        for (const biped::Side s : biped::sides) {
            // Fingers bend toward the palm: about the hand's x axis, one way on each hand.
            const double toPalm = s == biped::Side::Right ? 1 : -1;
            const bool holding = body.held(s) != nullptr;
            const double curl = solved.curl[biped::index(s)];
            for (std::size_t f = 1; f < fingerNames.size(); ++f) {
                for (std::size_t k = 0; k < 3; ++k) {
                    const double deg = holding ? tuning.gripDeg[k] : rest[k] * curl;
                    extra_[static_cast<std::size_t>(finger_[biped::index(s)][f][k])] =
                        math::rotX(toPalm * deg * d2r);
                }
            }
            // The thumb turns across the palm about the hand's long axis, then flexes a little.
            const double amount = holding ? 1.6 : curl;
            const auto& thumb = finger_[biped::index(s)][0];
            extra_[static_cast<std::size_t>(thumb[0])] =
                math::rotY(-toPalm * tuning.thumbOppositionDeg * amount * d2r);
            extra_[static_cast<std::size_t>(thumb[1])] =
                math::rotX(toPalm * tuning.thumbFlexDeg[0] * amount * d2r);
            extra_[static_cast<std::size_t>(thumb[2])] =
                math::rotX(toPalm * tuning.thumbFlexDeg[1] * amount * d2r);
        }
    }
    if (!crest_.empty() && solved.hairBend != 0) {
        // Swept back for a positive bend: about the head's lateral axis.
        const double deg = std::clamp(solved.hairBend, -tuning.crestLimitDeg, tuning.crestLimitDeg);
        for (const int joint : crest_) {
            extra_[static_cast<std::size_t>(joint)] = math::rotZ(deg * d2r);
        }
    }
    binding_.pose(solved, solved.unitsPerCm * 100, extra_, out);
}

SkinPose itemPose(const rig::AttachmentState& a, Quat handRotation, double unitsPerMetre) {
    const Vec3 y = a.direction;
    // The roll about the item's axis: the hand's forward axis, as far as it lies across the item.
    Vec3 x = math::rotate(handRotation, {1, 0, 0});
    x = x - y * math::dot(x, y);
    if (math::length(x) < 1e-6) {
        x = math::rotate(handRotation, {0, 0, 1});
        x = x - y * math::dot(x, y);
    }
    x = math::normalized(x);
    SkinPose out;
    out.originM = a.start * (1 / unitsPerMetre);
    out.palette = {model::toJointMatrix({x, y, math::cross(x, y), {}})};
    return out;
}

} // namespace prkos::character
