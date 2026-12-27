#include "prkos/motion/layers/drivers.hpp"

#include <cmath>

namespace prkos::layers {
namespace {
/// Slower than this share of the run she travels neither way.
constexpr double hardlyMoves = .1;

int wayOf(const platformer::Body& body, const platformer::Model& model) {
    return std::abs(body.velocity.x) < hardlyMoves * model.params.runSpeed ? 0 : body.velocity.x < 0 ? -1 : 1;
}
} // namespace

double jumpSpeed(const platformer::Model& model) {
    const double metres = model.jumpCurves.profiles().heightMetres(platformer::JumpKind::Jump);
    return std::sqrt(2 * model.params.gravity * metres * platformer::unitsPerMetre);
}

TakeOff takeOffOf(const DriverStep& s) {
    const platformer::Body &was = s.before, &is = s.body;
    if (s.over || is.onGround) {
        return TakeOff::None;
    }
    if (is.aerialDirection != 0 && was.aerialDirection == 0) {
        return TakeOff::Aerial;
    }
    if (is.wallJumpCount != was.wallJumpCount) {
        return TakeOff::Wall;
    }
    if (is.jumpsMade == 2 && was.jumpsMade != 2) {
        return TakeOff::Double;
    }
    if ((was.onGround || was.coyoteSeconds > 0) && is.jump && !was.jump) {
        return TakeOff::Jump;
    }
    return TakeOff::None;
}

void Drivers::reset(const platformer::Body& body) {
    flight_.reset();
    spin_.reset();
    leap_ = {};
    facing_.reset(body.facing < 0 ? -180 : 0);
    aside_.reset(0);
    sincePushOff_ = 1e9;
    state_ = State::Idle;
}

/// The wall she comes to: the one she will slide down, and off a wall the one across as well.
std::optional<LeapInput::Onto> Drivers::ontoWall(const platformer::Body& body, int from) const {
    const auto until = [&](int side) -> std::optional<LeapInput::Onto> {
        if (body.wall == side) {
            return LeapInput::Onto{side, 0, flight_.seconds()};
        }
        const auto seconds = flight_.meets(side);
        return seconds ? std::optional(LeapInput::Onto{side, *seconds, flight_.seconds()}) : std::nullopt;
    };
    if (const int side = flight_.slidesOn(); side != 0) {
        return until(side);
    }
    // (beside the one across and falling she does not hold on to it)
    return from != 0 && (body.wall != -from || body.velocity.y < 0) ? until(-from) : std::nullopt;
}

void Drivers::step(const Animation& animation, const DriverStep& s) {
    flight_.step(s.body, s.intent, s.level, s.model, s.walkCycle);
    if (s.body.ledge) {
        leap_ = {};
        if (!s.before.ledge) {
            spin_.finishTurn(animation.spin);
        }
        spin_.step(animation.spin, {}, s.seconds);
        sincePushOff_ = 1e9;
        aside_.step(animation.facing.asideDegPerSecond, animation.facing.wall, s.seconds);
        facing_.step(animation.facing.fastestDegPerSecond, s.body.ledge->side < 0 ? -180 : 0, s.seconds);
        return;
    }
    sincePushOff_ = s.body.wallJumpCount != s.before.wallJumpCount ? 0 : sincePushOff_ + s.seconds;
    const TakeOff takeOff = takeOffOf(s);
    const int pushedOff = takeOff == TakeOff::Wall ? s.body.wallJumpSide : 0;
    leap_.step(animation.leap,
               {.pushedOff = pushedOff,
                .onto = ontoWall(s.body, pushedOff != 0 ? pushedOff : leap_.from()),
                .holds = s.body.onGround || s.body.wallSliding},
               s.seconds);
    // (a turn over is done before she turns round for the wall)
    const auto turnsBy = [&] {
        const double clear = flight_.clearSeconds() - (flight_.slidesOn() != 0 ? animation.leap.seconds : 0);
        return s.body.wall != 0 || flight_.seconds() <= 0 ? 0 : std::max(s.seconds, clear);
    };
    SpinInput input{.takeOff = takeOff,
                    .way = wayOf(s.body, s.model),
                    .facesLeft = s.body.facing < 0,
                    .flightSeconds = turnsBy()};
    if (s.frame && s.frame->roll) {
        input.roll = {s.frame->roll->share, s.frame->roll->secondsLeft, !s.frame->roll->downSlope};
    }
    spin_.step(animation.spin, input, s.seconds);
    aside_.step(animation.facing.asideDegPerSecond, asideOf(animation.facing, state_), s.seconds);
    const bool turnsOver = spin_.leftDeg() > 0 && !spin_.endsQuickly();
    const double fastest = animation.facing.fastestDegPerSecond, yaw = facing_.yawDeg();
    if (leap_.on() && !s.strikes && !turnsOver) {
        facing_.follow(fastest, leap_.yawDeg(yaw), leap_.awayDeg(), s.seconds);
    } else if (leap_.keepsBackTo(animation.leap, yaw) && !s.strikes && !turnsOver) {
        facing_.step(fastest, leap_.awayDeg(), s.seconds);
    } else if (!input.roll && !spin_.rollsOut()) { // (a roll goes on the way it began)
        const bool ownWay = s.frame == nullptr || !s.body.onGround;
        facing_.step(fastest, ownWay ? (s.body.facing < 0 ? -180 : 0) : s.frame->yawTargetDeg, s.seconds);
    }
}

Moment Drivers::at(const Animation& animation, const DrawnMoment& m) {
    const double rise = -m.body.velocity.y / jumpSpeed(m.model);
    state_ =
        stateOf(animation.air, {.move = m.frame.move,
                                .risePerJump = rise,
                                .sincePushOff = sincePushOff_ - (1 - m.share) * platformer::fixedStepSeconds,
                                .onGround = m.body.onGround,
                                .ledge = m.body.ledge.has_value(),
                                .over = m.over,
                                .leaping = leap_.on(),
                                .turning = (spin_.hopping() && !leap_.on()) ||
                                           spin_.leftDeg() > animation.spin.shapeUntilDeg,
                                .tucked = spin_.tucked(),
                                .rollsOut = spin_.rollsOut(),
                                .before = state_});
    // (a strike goes by where she will be: at its contact, and after it at the end of its arc)
    const double turned = spin_.angleDeg(m.share);
    double turnsPerSecond = spin_.speedDegPerSecond();
    if (m.strike) {
        const double t = m.strike->seconds,
                     until = t < 0 ? -t : animation.arcs[m.strike->aim].back().ms / 1000 - t;
        if (until > platformer::fixedStepSeconds) {
            const double since = (1 - m.share) * platformer::fixedStepSeconds;
            turnsPerSecond =
                (spin_.aheadDeg(animation.spin, until - since, platformer::fixedStepSeconds) - turned) /
                until;
        }
    }
    animator::Frame::Support support = m.frame.support;
    if (m.stepsAside) {
        support.feetStand = {};
    }
    return {.generated = m.generated,
            .state = state_,
            .risePerJump = rise,
            .leap = {.turned = leap_.turned(facing_.yawDeg(m.share)),
                     .wall = leap_.side(),
                     .other = leap_.other(),
                     .betweenWalls = leap_.betweenWalls()},
            .alongPerRun = m.body.velocity.x / m.model.params.runSpeed,
            .box = m.box,
            .yawDeg = facing_.yawDeg(m.share),
            .turnsToDeg = facing_.targetDeg(),
            .asideDeg = aside_.yawDeg(m.share),
            .generatedAsideDeg = m.generatedAsideDeg,
            .spinDeg = turned,
            .spinDegPerSecond = turnsPerSecond,
            .turning = spin_.leftDeg() > 0,
            .outOfFall = m.frame.roll && !m.frame.roll->downSlope,
            .landsIn = flight_.landsIn(),
            .ground = m.ground,
            .support = support,
            .strike = m.strike,
            .seconds = m.seconds};
}
} // namespace prkos::layers
