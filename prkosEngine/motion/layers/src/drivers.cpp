#include "prkos/motion/layers/drivers.hpp"

#include <cmath>

namespace prkos::layers {
namespace {
/// Slower than this share of the run she travels neither way.
constexpr double hardlyMoves = .1;

int wayOf(const platformer::Body& body, const platformer::Model& model) {
    return std::abs(body.velocity.x) < hardlyMoves * model.params.runSpeed ? 0 : body.velocity.x < 0 ? -1 : 1;
}

/// The speed a throw to the jump's height takes: the jump's own curve starts with a kick far above it.
double jumpSpeed(const platformer::Model& model) {
    const double metres = model.jumpCurves.profiles().heightMetres(platformer::JumpKind::Jump);
    return std::sqrt(2 * model.params.gravity * metres * platformer::unitsPerMetre);
}
} // namespace

TakeOff takeOffOf(const SpinRules& rules, const DriverStep& s) {
    const platformer::Body &was = s.before, &is = s.body;
    if (s.over || is.onGround) {
        return TakeOff::None;
    }
    if (is.wallJumpCount != was.wallJumpCount || (is.aerialDirection != 0 && was.aerialDirection == 0)) {
        return TakeOff::Run;
    }
    if (is.jumpsMade == 2 && was.jumpsMade != 2) {
        return TakeOff::Double;
    }
    if ((was.onGround || was.coyoteSeconds > 0) && is.jump && !was.jump) {
        const bool runs = std::abs(is.velocity.x) > rules.runShare * s.model.params.runSpeed;
        return runs ? TakeOff::Run : TakeOff::Jump;
    }
    return TakeOff::None;
}

void Drivers::reset(const platformer::Body& body) {
    flight_.reset();
    spin_.reset();
    facing_.reset(body.facing < 0 ? -180 : 0);
    aside_.reset(0);
    sincePushOff_ = 1e9;
    state_ = State::Idle;
}

void Drivers::step(const Animation& animation, const DriverStep& s) {
    flight_.step(s.body, s.intent, s.level, s.model, s.walkCycle);
    sincePushOff_ = s.body.wallJumpCount != s.before.wallJumpCount ? 0 : sincePushOff_ + s.seconds;
    SpinInput input{.takeOff = takeOffOf(animation.spin, s),
                    .way = wayOf(s.body, s.model),
                    .facesLeft = s.body.facing < 0,
                    .flightSeconds = flight_.seconds()};
    if (s.frame && s.frame->roll) {
        input.roll = {s.frame->roll->share, s.frame->roll->secondsLeft};
    }
    spin_.step(animation.spin, input, s.seconds);
    aside_.step(animation.facing, asideOf(animation.facing, state_), s.seconds);
    if (!input.roll && !spin_.rollsOut()) { // (a roll goes on the way it began)
        const bool ownWay = s.frame == nullptr || !s.body.onGround;
        facing_.step(animation.facing, ownWay ? (s.body.facing < 0 ? -180 : 0) : s.frame->yawTargetDeg,
                     s.seconds);
    }
}

Moment Drivers::at(const Animation& animation, const DrawnMoment& m) {
    const double rise = -m.body.velocity.y / jumpSpeed(m.model);
    state_ =
        stateOf(animation.air, {.move = m.frame.move,
                                .risePerJump = rise,
                                .sincePushOff = sincePushOff_ - (1 - m.share) * platformer::fixedStepSeconds,
                                .onGround = m.body.onGround,
                                .over = m.over,
                                .turning = spin_.hopping() || spin_.leftDeg() > animation.spin.shapeUntilDeg,
                                .tucked = spin_.tucked(),
                                .rollsOut = spin_.rollsOut(),
                                .before = state_});
    return {.generated = m.generated,
            .state = state_,
            .risePerJump = rise,
            .box = m.box,
            .yawDeg = facing_.yawDeg(m.share),
            .turnsToDeg = facing_.targetDeg(),
            .asideDeg = aside_.yawDeg(m.share),
            .generatedAsideDeg = m.generatedAsideDeg,
            .spinDeg = spin_.angleDeg(m.share),
            .spinDegPerSecond = spin_.speedDegPerSecond(),
            .turning = spin_.leftDeg() > 0,
            .landsIn = flight_.landsIn(),
            .ground = m.ground,
            .wallArm = m.frame.wallArm,
            .strike = m.strike,
            .seconds = m.seconds};
}
} // namespace prkos::layers
