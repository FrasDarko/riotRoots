#include "play/session.hpp"

#include "prkos/math/twoBone.hpp"
#include "prkos/motion/rig/ik.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket::play {
namespace math = prkos::math;
namespace biped = prkos::biped;

void PassingDepth::step(bool driven, double seconds, bool reversed) {
    constexpr double offsetM = .46;
    const double goal = passing ? (driven ? -offsetM : offsetM) : 0;
    passing = false;
    previous_ = current_;
    if (goal != target_) {
        // The leg on the side we are moving toward opens the stance. If the
        // direction changes mid-step, bring the raised foot down first.
        from_ = current_;
        lead_ = (goal < from_.body) != reversed ? 0 : 1;
        if (from_.feet[0].lift + from_.feet[1].lift > .01) {
            lead_ = from_.feet[0].lift > from_.feet[1].lift ? 0 : 1;
        }
        duration_ = .30;
        target_ = goal;
        elapsed_ = 0;
    }
    if (elapsed_ >= duration_) {
        return;
    }
    elapsed_ = std::min(duration_, elapsed_ + seconds);
    const double t = elapsed_ / duration_;
    current_.moving = t < 1;
    current_.body = math::lerp(from_.body, target_, math::minimumJerk(t));
    for (std::size_t i = 0; i < 2; ++i) {
        const double phase = i == lead_ ? 2 * t : 2 * t - 1;
        const auto start = from_.feet[i];
        const double distance = std::abs(target_ - start.depth);
        const double lift = std::min(.155, .36 * distance);
        current_.feet[i] = {math::lerp(start.depth, target_, math::minimumJerk(phase)),
                            start.lift * (1 - math::smoothstep(phase)) + lift * math::bell(phase)};
    }
}

PassingDepth::Foot PassingDepth::foot(std::size_t group, double alpha) const {
    const auto a = previous_.feet[group], b = current_.feet[group];
    return {math::lerp(a.depth, b.depth, alpha), math::lerp(a.lift, b.lift, alpha)};
}

std::optional<biped::Solved> Batter::poseForPass(biped::Pose pose, const biped::Solved& base,
                                                 const biped::SolveOptions& options,
                                                 prkos::animator::Move move, double a) const {
    using prkos::animator::Move;
    const bool hop = crossing && move == Move::Air;
    if (!hop && (!depth.stepping() || (move != Move::Idle && move != Move::Gait))) {
        return {};
    }
    const auto right = depth.foot(0, a);
    const auto left = depth.foot(1, a);
    const double span = std::abs(right.depth - left.depth);
    const auto forward = math::rotate(base.worldRotation, {1, 0, 0});
    const double speed =
        std::sqrt(2 * tuning_->model.params.gravity * PassingDepth::hopMetres * unitsPerMetre);
    // At take-off the previous tick may still have zero velocity.
    const double vy = std::min(body.velocity.y, math::lerp(blend.previousVelocity.y, body.velocity.y, a));
    const double tuck = hop ? math::smoothstep(1 - std::abs(vy) / speed) : 0;
    if (!hop) {
        // Flex through the wide stance. The shoulders balance over the supporting boot.
        const double free = 1 - animator().swingState().w;
        pose.root.y +=
            unitsPerMetre * free * (.075 * math::smoothstep(span / .46) + .14 * (right.lift + left.lift));
        pose.tilt += free * .8 * (right.lift - left.lift);
    }
    const auto hips = biped::solve(rig(), pose, options);
    for (const auto side : biped::sides) {
        const auto thigh = biped::sided(biped::ThighR, side);
        const auto shin = biped::sided(biped::ShankR, side);
        const auto boot = biped::sided(biped::FootR, side);
        const auto foot = side == biped::Side::Right ? right : left;
        auto ankle = base.bones[shin].end;
        const auto hip = hips.bones[thigh].start;
        const double sign = side == biped::Side::Right ? 1 : -1;
        if (hop) {
            // Pull both knees forward with one boot slightly behind the other.
            const auto folded =
                hip + (forward * (.18 + sign * .07) + math::Vec3{0, .34 + sign * .025, 0}) * unitsPerMetre;
            ankle = math::lerp(ankle, folded, tuck);
        } else {
            ankle.z += (foot.depth - depth.drawn(a)) * unitsPerMetre;
            ankle.y -= foot.lift * unitsPerMetre;
        }
        const auto pole = math::rotate(base.bones[thigh].rotation, {1, 0, 0});
        const auto leg =
            prkos::rig::twoBone(rig().skeleton(), hips, thigh, shin, ankle, math::lerp(pole, forward, tuck));
        pose.setRotation(thigh, leg.upper);
        pose.setRotation(shin, leg.lower);
        const auto chain = hips.bones[biped::Pelvis].rotation * leg.upper * leg.lower;
        pose.setRotation(boot, math::conjugate(chain) * base.bones[boot].rotation);
    }
    return biped::solve(rig(), pose, options);
}

void CrawlerBot::poseForPass(double alpha) {
    // Alternate diagonal pairs, leaving the other two claws planted in depth.
    // Work along the surface normal so the same motion works on a wall.
    const auto n = prkos::crawler::bodyFrame(drawn_.pitchRad).up;
    const math::Vec3 up{n.x, n.y, 0};
    const auto first = depth.foot(0, alpha), second = depth.foot(1, alpha);
    // At full separation the two supports straddle the entire crossing.
    // Fold the legs under the case to let the boots clear the eye stalks.
    const double wide = math::smoothstep((std::abs(first.depth - second.depth) - .46) / .46);
    const auto dip = up * (-(.22 * (first.lift + second.lift) + .13 * wide) * unitsPerMetre);
    drawn_.position = drawn_.position + dip;
    drawn_.seat = drawn_.seat + dip;
    const double scale = unitsPerMetre / 100;
    const double upper = rig_.femurCm * scale, lower = rig_.tibiaCm * scale;
    math::TwoBoneLimits limits;
    limits.shortest = std::abs(upper - lower) + .001;
    limits.longest = upper + lower - .001;
    for (std::size_t i = 0; i < drawn_.legs.size(); ++i) {
        auto& leg = drawn_.legs[i];
        const auto foot = i == 1 || i == 2 ? first : second;
        const auto sole = leg.foot - leg.ankle;
        auto target = leg.ankle + up * (foot.lift * unitsPerMetre);
        target.z += (foot.depth - drawnDepthM_) * unitsPerMetre;
        leg.hip = leg.hip + dip;
        const auto delta = target - leg.hip;
        const auto horizontal = delta - up * math::dot(delta, up);
        if (math::length(horizontal) > 1e-6) {
            leg.base = leg.hip + math::normalized(horizontal) * (rig_.coxaCm * scale);
        }
        const auto ik = math::reachTwoBone(leg.base, target, upper, lower, up, limits);
        leg.knee = ik.middle;
        leg.ankle = ik.end;
        leg.foot = leg.ankle + sole;
        leg.grip *= 1 - .8 * math::smoothstep(foot.lift / .12);
    }
}

bool Session::overlap(const Batter& b, const CrawlerBot& c) const {
    // Test the footprint in the walk plane, independent of the separation already drawn.
    // Turn the machine's stance with it on a wall or a ceiling.
    const auto& rig = c.rig();
    const auto& params = tuning_->batter.model.params;
    const auto& state = c.state;
    const auto centre = state.placed ? state.centre : state.startCentre;
    const auto up = prkos::crawler::bodyFrame(state.placed ? c.pose().pitchRad : state.startRollRad).up;
    constexpr double unitsPerCm = unitsPerMetre / 100;
    const double halfWidth = rig.widthCm * unitsPerCm / 2;
    const double halfHeight = rig.heightCm * unitsPerCm / 2;
    const auto middle = centre + up * (halfHeight - rig.rideHeightCm * unitsPerCm);
    const double height = params.height;
    return std::abs(b.body.position.x - middle.x) <
               params.width / 2 + std::abs(up.y) * halfWidth + std::abs(up.x) * halfHeight &&
           std::abs(b.body.position.y - height / 2 - middle.y) <
               height / 2 + std::abs(up.y) * halfHeight + std::abs(up.x) * halfWidth;
}

void Session::changePlaces(CharacterRef before, CharacterRef after) {
    if (before.kind == after.kind || !has(before) || !has(after)) {
        return;
    }
    const bool toBatter = after.kind == CharacterKind::Batter;
    Batter& b = batter(toBatter ? after.index : before.index);
    const int machine = toBatter ? before.index : after.index;
    const auto& params = tuning_->batter.model.params;
    // Keep an ongoing jump intact. Under a low ceiling just pass in depth.
    if (b.body.onGround && overlap(b, crawler(machine)) &&
        !prkos::platformer::boxHits(arena_->solid, b.body.position, params.width,
                                    params.height + PassingDepth::hopMetres * unitsPerMetre)) {
        b.crossing = machine;
    }
}

void Session::stepDepth() {
    // Keep the pair separated through the hop even when her feet clear its knees.
    for (int i = 0; i < batterCount(); ++i) {
        Batter& b = batter(i);
        for (int j = 0; j < crawlerCount(); ++j) {
            CrawlerBot& c = crawler(j);
            if (b.crossing == j || overlap(b, c)) {
                b.depth.passing = c.depth.passing = true;
            }
        }
    }
    for (int i = 0; i < batterCount(); ++i) {
        batter(i).depth.step(controls_.driverOf({CharacterKind::Batter, i}).has_value(),
                             prkos::platformer::fixedStepSeconds, batter(i).body.facing < 0);
    }
    for (int j = 0; j < crawlerCount(); ++j) {
        crawler(j).depth.step(controls_.driverOf({CharacterKind::Crawler, j}).has_value(),
                              prkos::platformer::fixedStepSeconds);
    }
}

} // namespace seedAndSprocket::play
