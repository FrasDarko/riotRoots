#include "workbench/movementTuning.hpp"

#include <algorithm>
#include <cstdio>

namespace puppetworks {
namespace {
namespace pl = prkos::platformer;

bool sameProfile(const pl::SpeedProfile& a, const pl::SpeedProfile& b) {
    return a.riseSeconds == b.riseSeconds && a.stopSeconds == b.stopSeconds && a.rise == b.rise &&
           a.stop == b.stop;
}
bool sameProfile(const pl::JumpProfile& a, const pl::JumpProfile& b) {
    return a.heightStatures == b.heightStatures && a.riseSeconds == b.riseSeconds &&
           a.fallSeconds == b.fallSeconds && a.rise == b.rise && a.fall == b.fall;
}
bool sameRhythm(const pl::ClimbRhythmParams& a, const pl::ClimbRhythmParams& b) {
    return a.cycleSeconds == b.cycleSeconds && a.duty == b.duty && a.pushPhase == b.pushPhase &&
           a.betweenShare == b.betweenShare && a.sharpness == b.sharpness;
}

std::string metres(double value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.2f m", value);
    return text;
}

} // namespace

pl::Model buildModel(const MovementTuning& tuning) {
    pl::Model model;
    model.params = tuning.params;
    model.speedCurves = pl::SpeedCurves(tuning.speed);
    model.jumpCurves = pl::JumpCurves(tuning.jump);
    model.climbRhythm = pl::ClimbRhythm(tuning.climb);
    return model;
}

bool refreshModel(pl::Model& model, const MovementTuning& tuning) {
    model.params = tuning.params; // thirty numbers: copied every time
    bool changed = false;
    const pl::SpeedProfiles& speed = model.speedCurves.profiles();
    if (!sameProfile(speed.run, tuning.speed.run) || !sameProfile(speed.walk, tuning.speed.walk)) {
        model.speedCurves = pl::SpeedCurves(tuning.speed);
        changed = true;
    }
    const pl::JumpProfiles& jump = model.jumpCurves.profiles();
    if (!sameProfile(jump.jump, tuning.jump.jump) || !sameProfile(jump.doubleJump, tuning.jump.doubleJump) ||
        jump.statureMetres != tuning.jump.statureMetres) {
        model.jumpCurves = pl::JumpCurves(tuning.jump);
        changed = true;
    }
    if (!sameRhythm(model.climbRhythm.params(), tuning.climb)) {
        model.climbRhythm = pl::ClimbRhythm(tuning.climb);
        changed = true;
    }
    return changed;
}

const std::vector<ParamGroup>& paramGroups() {
    static const std::vector<ParamGroup> groups = [] {
        using P = pl::Params;
        struct Section {
            std::string_view title;
            std::vector<double P::*> members;
        };
        const std::vector<Section> sections{
            {"Ground and air",
             {&P::width, &P::height, &P::runSpeed, &P::walkSpeed, &P::slopeAcceleration, &P::airAcceleration,
              &P::gravity, &P::ballisticJumpSpeed, &P::maxFallSpeed, &P::stepUp, &P::coyoteSeconds,
              &P::jumpBufferSeconds, &P::releaseKeeps}},
            {"Wall",
             {&P::wallSlideSpeed, &P::wallFriction, &P::wallJumpAwaySpeed, &P::wallJumpUpSpeed,
              &P::wallJumpSecondKeeps, &P::wallJumpLaterKeeps, &P::wallBackSeconds, &P::wallReachShare,
              &P::wallFromShare, &P::wallToShare, &P::wallLeanMaxDeg, &P::wallCoyoteSeconds,
              &P::contactAheadSeconds, &P::wallAheadSeconds}},
            {"Landing", {&P::rollFromDropMetres}},
            {"Steep ground",
             {&P::climbSpeed, &P::climbMinDeg, &P::climbMaxDeg, &P::slideMinDeg, &P::slideGravityShare,
              &P::slideMaxSpeed, &P::slideDeceleration, &P::slideRollSpeed, &P::leaveSlopeHeight}},
            {"Aerial", {&P::aerialHeight, &P::aerialMinSpeed}},
        };
        // (the game never has her crouch)
        constexpr std::array idle{&P::crouchHeight, &P::crouchSpeed, &P::crouchDeceleration,
                                  &P::crouchBelowSpeed};
        std::vector<ParamGroup> out;
        std::vector<bool> placed(pl::paramSliders().size(), false);
        for (const Section& section : sections) {
            ParamGroup group{section.title, {}};
            for (std::size_t i = 0; i < pl::paramSliders().size(); ++i) {
                const pl::ParamSlider& slider = pl::paramSliders()[i];
                if (std::ranges::find(section.members, slider.member) != section.members.end()) {
                    group.sliders.push_back(&slider);
                    placed[i] = true;
                }
            }
            if (!group.sliders.empty()) {
                out.push_back(std::move(group));
            }
        }
        ParamGroup other{"Other", {}};
        for (std::size_t i = 0; i < placed.size(); ++i) {
            if (!placed[i] && std::ranges::find(idle, pl::paramSliders()[i].member) == idle.end()) {
                other.sliders.push_back(&pl::paramSliders()[i]);
            }
        }
        if (!other.sliders.empty()) {
            out.push_back(std::move(other));
        }
        return out;
    }();
    return groups;
}

PhysicsSummary physicsSummary(const pl::Model& model, double rollSpeedMs) {
    const pl::JumpSummary s = pl::jumpSummary(model);
    const auto roll = [](bool rolls) { return rolls ? std::string(" (roll)") : std::string(); };
    char speed[32];
    std::snprintf(speed, sizeof speed, "%g m/s", rollSpeedMs);
    return {"Jump: tap " + metres(s.tapApexMetres) + " … hold " + metres(s.heldApexMetres) + ", double +" +
                metres(s.doubleApexMetres),
            "landing like a real drop of " + metres(s.landingDropMetres) + roll(s.landingRolls) +
                ", after a double jump " + metres(s.doubleLandingDropMetres) + roll(s.doubleLandingRolls) +
                "; rolls from " + speed};
}

} // namespace puppetworks
