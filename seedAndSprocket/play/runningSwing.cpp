// A crossover step or a tucked leap before a running swing. The turn is
// complete by the time the barrel can strike a target.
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
    playPose_.reset();
    for (const auto& event : frame->swingEvents) {
        if (event.kind == biped::SwingEvent::Kind::Strike && swingIn.setupSeconds > 0) {
            runSwing_ = RunSwing{leapNext_};
            leapNext_ = !leapNext_;
        } else if (event.kind == biped::SwingEvent::Kind::End) {
            runSwing_.reset();
        }
    }
    const auto& swing = animator().swingState();
    if (runSwing_ && !crossing) {
        const double turn = RunSwing::seconds + .3 * swing.strike.Tc;
        const double u = (swing.t - swing.strike.D + RunSwing::seconds) / turn;
        const bool turning = u > 0 && u < 1 && !swing.active;
        // Keep the same support through the hit and the first strides out of it.
        if (turning || (body.onGround && !depth.stepping() && frame->move == prkos::animator::Move::Gait)) {
            poseForTurn(turning ? u : 0, options);
            return;
        }
    }
    poseForPass(options);
}

void Batter::poseForTurn(double u, const biped::SolveOptions& options) {
    using namespace prkos::biped;
    const auto& base = frame->solved;
    auto pose = frame->pose;
    const bool jump = runSwing_->leap;
    const double weight = math::hump(u, .22, .24);
    const double turn = math::smoothstep(u);
    // Incline into the turn, keeping the hips low on the supporting step.
    pose.yawDeg += 360 * turn;
    pose.tilt += .16 * weight;
    pose.spin *= 1 - weight;
    // Keep the rise and fall of the actual stride. Only the supporting
    // step compresses into the pivot. A leap gets its height from physics.
    const double flight = jump ? math::hump((u - .09) / .64, .29, .41) : 0;
    const double crouch = jump ? .07 * (1 - flight) : .12;
    pose.root.y += crouch * weight * unitsPerMetre;
    const auto hips = u > 0 ? solve(rig(), pose, options) : base;
    for (const auto side : sides) {
        const auto thigh = sided(ThighR, side);
        const auto shin = sided(ShankR, side);
        const auto boot = sided(FootR, side);
        const auto tip = sided(TipR, side);
        const auto heel = sided(HeelR, side);
        const auto* step = animator().gaitFoot(side);
        const bool supporting = body.onGround && step && step->stance;
        // At toe-off the first free pose still has the last loaded leg angles,
        // but the hips have already travelled another frame. Lift the toe clear
        // of the old footprint before the boot can follow that translation.
        const double free = !step || !body.onGround ? flight
                            : supporting            ? 0
                                                    : math::hump(step->swingU, .21, .24);
        double floor = drawnPosition.y - (.05 + .13 * free) * weight * unitsPerMetre;
        const double sole = std::max(base.points[tip].y, base.points[heel].y);
        if (!supporting && step && body.onGround) {
            const double toLand = math::smoothstep((1 - step->swingU) / .16);
            const double ground = step->predicted
                                      ? math::lerp(drawnPosition.y, step->predicted->y, 1 - toLand)
                                      : drawnPosition.y;
            floor = ground - std::max(.065 * toLand, (.05 + .13 * free) * weight) * unitsPerMetre;
            if (u == 0 && sole <= floor) {
                continue;
            }
        }
        const bool rear = side == Side::Right;
        const auto forward = math::rotate(hips.bones[Pelvis].rotation, {1, 0, rear ? .2 : -.2});
        const auto pole = math::lerp(math::rotate(base.worldRotation, {1, 0, 0}), forward, weight);
        const auto footTurn = hips.bones[Pelvis].rotation * math::rotZ(supporting ? -.81
                                                                       : rear     ? -.72
                                                                                  : -.42);
        auto shoe = math::slerp(base.bones[boot].rotation, footTurn, weight);
        auto target = base.bones[shin].end;
        // Only the free leg may travel with the turn. Carry it across the
        // centre line and unfold it toward the gait's next contact.
        const auto folded = hips.bones[thigh].start +
                            math::rotate(hips.bones[Pelvis].rotation,
                                         {rear ? -.27 : .17, jump ? -.31 : -.35, rear ? .09 : -.09}) *
                                unitsPerMetre;
        target = math::lerp(target, folded, weight * free);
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
            const double reach =
                std::max(math::smoothstep((std::abs(behind) - .22) / .31) * weight, .46 * rise);
            // Lift before the leg runs out of reach, then let the toe travel
            // with the hip. While loaded it stays put as the pelvis passes.
            anchor.y -= reach * .18 * unitsPerMetre;
            floor = anchor.y;
            const double release = math::smoothstep((reach - .28) / .68);
            anchor.x += (drawnPosition.x - anchor.x) * (.61 * release);
            const double plant = math::smoothstep((-behind - .06) / .20);
            shoe = math::slerp(shoe, base.worldRotation * math::rotZ(slope - .06), plant * (1 - weight));
            shoe = math::slerp(shoe, base.worldRotation * math::rotZ(slope - 1.04), rise * (1 - weight));
            const auto localTip = math::rotate(math::conjugate(base.bones[boot].rotation),
                                               base.points[tip] - base.bones[shin].end);
            target = anchor - math::rotate(shoe, localTip);
        } else if (body.onGround) {
            target.y -= std::max(0., sole - floor) * (1 - weight);
        }
        // Account for ankle limits after IK. On contact the residual is
        // measured from the footprint, never from last frame's solved foot.
        for (int pass = 0; pass < 3; ++pass) {
            const auto leg = prkos::rig::twoBone(rig().skeleton(), hips, thigh, shin, target, pole);
            pose.setRotation(thigh, leg.upper);
            pose.setRotation(shin, leg.lower);
            const auto chain = hips.bones[Pelvis].rotation * leg.upper * leg.lower;
            pose.setRotation(boot, math::conjugate(chain) * shoe);
            if (!body.onGround || pass == 2) {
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
