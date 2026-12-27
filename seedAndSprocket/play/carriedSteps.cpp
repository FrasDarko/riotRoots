// The steps under a raised bat: the swing moves her hips, and the boots keep the gait's footprints.
#include "play/batter.hpp"

#include "prkos/math/easing.hpp"
#include "prkos/motion/rig/ik.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace seedAndSprocket::play {
namespace math = prkos::math;
namespace biped = prkos::biped;

void Batter::poseForPlay(const biped::SolveOptions& options) {
    // While she carries a raised bat, until the follow-through has faded into the gait; a stop in that time
    // finishes the step she is in.
    const bool running = frame->move == prkos::animator::Move::Gait ||
                         (frame->move == prkos::animator::Move::Idle && (intent.move != 0 || playPose_));
    if (running && body.onGround && !crossing && !depth.stepping() && !buttons.walk &&
        animator().swingState().w > 0) {
        poseForCarry(options);
        return;
    }
    playPose_ = poseForPass(frame->pose, frame->solved, options, frame->move, blend.alpha);
}

void Batter::poseForCarry(const biped::SolveOptions& options) {
    using namespace prkos::biped;
    const auto& base = frame->solved;
    auto pose = frame->pose;
    const math::Vec3 pole{double(body.facing), 0, 0};
    for (const auto side : sides) {
        const auto thigh = sided(ThighR, side);
        const auto shin = sided(ShankR, side);
        const auto boot = sided(FootR, side);
        const auto tip = sided(TipR, side);
        const auto heel = sided(HeelR, side);
        const auto* step = animator().gaitFoot(side);
        const bool supporting = step && step->stance;
        // At toe-off the first free pose still has the last loaded leg angles,
        // but the hips have already travelled another frame. Lift the toe clear
        // of the old footprint before the boot can follow that translation.
        double floor = drawnPosition.y;
        if (!supporting && step) {
            const double toLand = math::smoothstep((1 - step->swingU) / .16);
            const double ground = step->predicted
                                      ? math::lerp(drawnPosition.y, step->predicted->y, 1 - toLand)
                                      : drawnPosition.y;
            floor = ground - .065 * toLand * unitsPerMetre;
        }
        auto shoe = base.bones[boot].rotation;
        auto target = step && step->ankle ? *step->ankle : base.bones[shin].end;
        math::Vec3 anchor = base.points[tip];
        if (supporting) {
            // The run rolls onto the toe, 26.3 cm from the gait's heel.
            // Rotate the shoe about that fixed point in the walk plane.
            const double slope = step->slopeDeg * std::numbers::pi / 180;
            const double length = 26.3 * rig().unitsPerCm();
            anchor =
                step->footprint + math::Vec3{body.facing * std::cos(slope), -std::sin(slope), 0} * length;
            const double behind = body.facing * (drawnPosition.x - anchor.x) / unitsPerMetre;
            const double rise = math::smoothstep((behind - .28) / .19);
            // Lift before the leg runs out of reach, then let the toe travel
            // with the hip. While loaded it stays put as the pelvis passes.
            const double reach = .46 * rise;
            anchor.y -= reach * .18 * unitsPerMetre;
            floor = anchor.y;
            const double release = math::smoothstep((reach - .28) / .68);
            anchor.x += (drawnPosition.x - anchor.x) * (.61 * release);
            const double plant = math::smoothstep((-behind - .06) / .20);
            shoe = math::slerp(shoe, base.worldRotation * math::rotZ(slope - .06), plant);
            shoe = math::slerp(shoe, base.worldRotation * math::rotZ(slope - 1.04), rise);
            const auto localTip = math::rotate(math::conjugate(base.bones[boot].rotation),
                                               base.points[tip] - base.bones[shin].end);
            target = anchor - math::rotate(shoe, localTip);
        } else {
            const double sole = std::max(base.points[tip].y, base.points[heel].y);
            target.y = std::min(target.y, floor - (sole - base.bones[shin].end.y));
            if (!step && playPose_) {
                // Gait drops its targets on the first idle frame. Finish the
                // last step from the boot we drew, keeping it off the floor.
                const auto from = playPose_->bones[shin].end;
                const double distance = math::length(target - from);
                const double travel = 4 * unitsPerMetre * frameSeconds;
                if (distance > travel) {
                    const double take = travel / distance;
                    target = math::lerp(from, target, take);
                    shoe = math::slerp(playPose_->bones[boot].rotation, shoe, take);
                    floor -= std::min(.06 * unitsPerMetre, .4 * (distance - travel));
                } else if (sole <= floor) {
                    continue;
                }
            }
        }
        // Account for ankle limits after IK. On contact the residual is
        // measured from the footprint, never from last frame's solved foot.
        constexpr int passes = 5;
        for (int pass = 0; pass < passes; ++pass) {
            const auto leg = prkos::rig::twoBone(rig().skeleton(), base, thigh, shin, target, pole);
            pose.setRotation(thigh, leg.upper);
            pose.setRotation(shin, leg.lower);
            const auto chain = base.bones[Pelvis].rotation * leg.upper * leg.lower;
            pose.setRotation(boot, math::conjugate(chain) * shoe);
            if (pass + 1 == passes) {
                break;
            }
            const auto foot = solve(rig(), pose, options);
            auto error = supporting ? anchor - foot.points[tip] : math::Vec3{};
            error.y = std::min(error.y, floor - std::max(foot.points[tip].y, foot.points[heel].y));
            if (math::length(error) < .1 * rig().unitsPerCm()) {
                break;
            }
            target = target + error;
        }
    }
    playPose_ = solve(rig(), pose, options);
}

} // namespace seedAndSprocket::play
