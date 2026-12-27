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

BipedSkin::BipedSkin(std::shared_ptr<const model::Model> model, const biped::Body& body,
                     const BindingOptions& options)
    : model_(std::move(model)), binding_(*model_, body.skeleton(), biped::bindPose(body), options) {
    if (binding_.unmatchedBones().size() == static_cast<std::size_t>(biped::boneCount)) {
        throw std::runtime_error("character: the model '" + model_->name + "' has none of the body's joints");
    }
    // A finger or crest joint is found by the body's name for it, unless the descriptor renames it.
    const auto joint = [&](const std::string& name) {
        const auto renamed = options.jointOfBone.find(name);
        return model_->findJoint(renamed != options.jointOfBone.end() ? renamed->second : name);
    };
    fingers_ = true;
    for (const biped::Side s : biped::sides) {
        for (std::size_t f = 0; f < fingerNames.size(); ++f) {
            for (std::size_t k = 0; k < 3; ++k) {
                const std::string name = std::string(fingerNames[f]) + std::to_string(k + 1) +
                                         (s == biped::Side::Right ? "_R" : "_L");
                const int found = joint(name);
                finger_[biped::index(s)][f][k] = found;
                fingers_ = fingers_ && found >= 0;
            }
        }
    }
    for (int i = 1;; ++i) {
        const int found = joint("crest" + std::to_string(i));
        if (found < 0) {
            break;
        }
        crest_.push_back(found);
    }
    extra_.assign(model_->joints.size(), Quat{});
}

std::vector<int> BipedSkin::shadowJoints() const {
    std::vector<int> owners(model_->joints.size(), -1);
    const auto assign = [&](int joint, int owner) {
        if (joint >= 0) {
            owners[std::size_t(joint)] = owner;
        }
    };
    const auto keep = [&](biped::Bone bone) {
        const int joint = binding_.jointOf(bone);
        assign(joint, joint);
    };
    keep(biped::Pelvis);
    keep(biped::Head);
    // Fit one chest around the spine. Prefer its middle joint when the skin has it.
    int chest = -1;
    for (const auto bone : {biped::Spine2, biped::Spine1, biped::Spine3}) {
        const int joint = binding_.jointOf(bone);
        if (chest < 0) {
            chest = joint;
        }
        assign(joint, chest);
    }
    // Fit the neck with the head so it reaches down to the shoulders as the head tilts.
    const int head = binding_.jointOf(biped::Head);
    assign(binding_.jointOf(biped::Neck), head >= 0 ? head : chest);
    assign(binding_.jointOf(biped::ClavicleL), chest);
    assign(binding_.jointOf(biped::ClavicleR), chest);
    for (const auto side : biped::sides) {
        for (const auto bone :
             {biped::UpperarmR, biped::ForearmR, biped::HandR, biped::ThighR, biped::ShankR, biped::FootR}) {
            keep(biped::sided(bone, side));
        }
        const int hand = binding_.jointOf(biped::sided(biped::HandR, side));
        for (const auto& finger : finger_[biped::index(side)]) {
            for (const int joint : finger) {
                assign(joint, hand);
            }
        }
        assign(binding_.jointOf(biped::sided(biped::ToesR, side)),
               binding_.jointOf(biped::sided(biped::FootR, side)));
    }
    return owners;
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
    SkinPose out;
    itemPose(a, handRotation, unitsPerMetre, out);
    return out;
}

void itemPose(const rig::AttachmentState& a, Quat handRotation, double unitsPerMetre, SkinPose& out) {
    const Vec3 y = a.direction;
    // The roll about the item's axis: the hand's forward axis, as far as it lies across the item.
    Vec3 x = math::rotate(handRotation, {1, 0, 0});
    x = x - y * math::dot(x, y);
    if (math::length(x) < 1e-6) {
        x = math::rotate(handRotation, {0, 0, 1});
        x = x - y * math::dot(x, y);
    }
    x = math::normalized(x);
    out.originM = a.start * (1 / unitsPerMetre);
    out.palette.resize(1);
    out.palette.front() = model::toJointMatrix({x, y, math::cross(x, y), {}});
}

} // namespace prkos::character
