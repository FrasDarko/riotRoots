#include "prkos/motion/platformer/step.hpp"

#include "ground.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/math/spring.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::platformer {
namespace {
using collision::SolidQuery;
constexpr double pi = std::numbers::pi;

// JavaScript's Math.sign for finite numbers: 0 for either zero.
double sign(double v) {
    return v > 0 ? 1.0 : v < 0 ? -1.0 : 0.0;
}

// What a step works with besides the body.
struct Frame {
    double dt;
    const Intent& intent;
    const Level& level;
    SolidQuery solid;
    const Model& model;
    const Params& PL;
    WalkCycleQuery walkCycle;
    int dir; // the move asked: -1, 0, +1
};

// The crouch: asked for on the ground (not on steep ground, not in an aerial); from a run only once
// slowed to the walk; up again where the standing box has room.
void updateCrouch(Body& p, const Frame& f) {
    const Params& PL = f.PL;
    p.crouchAsked = f.intent.crouch && p.onGround && !p.climb && !p.slide && p.aerialDirection == 0;
    if (p.crouchAsked && (p.crouching || std::abs(p.velocity.x) <= PL.crouchBelowSpeed)) {
        p.crouching = true;
    } else if (!p.crouchAsked && p.crouching && !boxHits(f.solid, p.position, PL.width, PL.height)) {
        p.crouching = false;
    }
}

// Sliding down steep ground: the horizontal speed it came with is kept (along the slope that is the
// speed over cos), gravity along the slope speeds it up to the cap, pressing down the slope helps.
void slideSpeed(Body& p, const Frame& f, bool wasSlide) {
    const Params& PL = f.PL;
    const double a = p.slide->angleDeg * pi / 180;
    const double cs = std::cos(a);
    const int sd = p.slide->side;
    if (!wasSlide) {
        p.slideEntrySpeed = std::max(0.0, p.velocity.x * sd);
    }
    double along = p.velocity.x * sd / cs;
    if (along < 0) {
        // Still going up it: she turns round.
        along = std::min(0.0, along + 0.5 * PL.slopeAcceleration * f.dt);
        p.slide->speedAlong = 0;
        p.velocity.x = sd * along * cs;
        return;
    }
    const double acc = PL.gravity * std::sin(a) * PL.slideGravityShare + (f.dir == sd    ? 0.3
                                                                          : f.dir == -sd ? -0.5
                                                                                         : 0.0) *
                                                                             PL.slopeAcceleration;
    const double cap = std::max(PL.slideMaxSpeed, p.slideEntrySpeed / cs);
    along = along > cap ? std::max(cap, along - PL.slideDeceleration * f.dt)
                        : std::max(0.0, std::min(cap, along + acc * f.dt));
    p.slide->speedAlong = along;
    p.velocity.x = sd * along * cs;
}

// Climbing steep ground: the base speed along the slope goes to what is asked; the body moves at the base
// times the limbs' rhythm at the cycle's phase, which runs on in time.
void climbSpeed(Body& p, const Frame& f, bool wasClimb) {
    const Params& PL = f.PL;
    const int sd = p.climb->side;
    const double angle = std::max(0.0, p.climb->angleDeg);
    const double cs = std::cos(angle * pi / 180);
    // Onto the slope: the speed it came with goes on.
    if (!wasClimb || !p.climbBaseSpeed) {
        p.climbBaseSpeed = std::max(0.0, p.velocity.x * sd) / cs;
    }
    // Where the ground under the character is nearly level the climb is the gait, toward the climb's own as
    // the ground steepens.
    p.climbShare = math::smoothstep((angle - 8) / 22);
    double base = *p.climbBaseSpeed;
    // (where the slope turns into a wall she holds on)
    const bool goesOn = (f.dir == sd || p.climb->finishes) && !p.steepWallAhead;
    const double target = goesOn ? speedUphill(PL, f.intent.walk ? PL.walkSpeed : PL.runSpeed, angle) : 0.0;
    base = base > target ? std::max(target, base - PL.climbAcceleration * f.dt)
                         : std::min(target, base + PL.climbAcceleration * f.dt);
    p.climbBaseSpeed = base;
    const detail::ClimbRate rate = detail::climbRate(p, f.model, f.walkCycle);
    p.climbPhase += rate.frequency * f.dt;
    p.velocity.x = sd * base * (1 + (f.model.climbRhythm.speedShare(p.climbPhase) - 1) * rate.pushShare) * cs;
}

// On level ground the speed curves (uphill to a lower speed); slowing to a crouch its own deceleration; in
// the air a constant acceleration, or the speed kept (an aerial; a flight off a slope while nothing is
// pressed against it).
void levelSpeed(Body& p, const Frame& f, bool low) {
    const Params& PL = f.PL;
    double speed = low ? PL.crouchSpeed : f.intent.walk ? PL.walkSpeed : PL.runSpeed;
    if (p.onGround && f.dir != 0) {
        const double rise = f.dir * detail::averageRiseDeg(f.solid, PL, p.position.x, p.position.y);
        if (rise > PL.fullSpeedDeg) {
            speed = speedUphill(PL, speed, rise) * std::cos(rise * pi / 180);
        }
    }
    const double target = f.dir * speed;
    // (off a wall the push is hers: input back to it, or none, takes hold little by little)
    const bool pushed = !p.onGround && p.wallBackSeconds > 0 && f.dir != -p.wallJumpSide;
    const double a = (p.onGround ? PL.slopeAcceleration : PL.airAcceleration) * f.dt *
                     (pushed ? std::max(0.0, 1 - p.wallBackSeconds / PL.wallBackSeconds) : 1);
    double& vx = p.velocity.x;
    const bool keep = (p.aerialDirection != 0 && !p.onGround) ||
                      (p.slopeFlight && !p.onGround && f.dir * vx >= 0 && std::abs(vx) >= std::abs(target));
    if (keep) {
        return;
    }
    if (p.onGround && low && std::abs(vx) > PL.crouchSpeed) {
        vx = sign(vx) * std::max(PL.crouchSpeed, std::abs(vx) - PL.crouchDeceleration * f.dt);
    } else if (p.onGround) {
        vx = f.model.speedCurves.step(vx, target, f.dt, {PL.runSpeed, PL.walkSpeed}, f.intent.walk || low,
                                      p.groundSpeedPoint);
    } else {
        vx = vx < target ? std::min(target, vx + a) : std::max(target, vx - a);
    }
}

// The front aerial: from the ground or its coyote time, not on steep ground. A ballistic hop of the
// aerial's height, along at its least speed or the speed it has.
void startAerial(Body& p, const Frame& f) {
    const Params& PL = f.PL;
    if (p.aerialBufferSeconds > 0 && (p.onGround || p.coyoteSeconds > 0) && !p.climb && !p.slide) {
        const int d = f.dir != 0 ? f.dir : p.facing;
        p.facing = d;
        p.velocity.x = d * std::max(p.velocity.x * d > 0 ? std::abs(p.velocity.x) : 0.0, PL.aerialMinSpeed);
        p.velocity.y = -std::sqrt(2 * PL.gravity * PL.aerialHeight);
        p.jump.reset();
        p.jumpsMade = 2;
        p.jumpBufferSeconds = 0;
        p.coyoteSeconds = 0;
        p.onGround = false;
        p.aerialDirection = d;
        p.aerialStarted = AerialStart{d, false, std::nullopt};
    }
    p.aerialBufferSeconds = std::max(0.0, p.aerialBufferSeconds - f.dt);
}

// The walls beside the box in the air: the one it touches (the side pressed first), the nearest one in a
// jump's reach, and its coyote time. A wall gives the double jump back, and one across from the last one
// jumped off makes the next jump whole.
void findWall(Body& p, const Frame& f) {
    const int first = f.dir != 0 ? f.dir : p.facing;
    p.wall = p.onGround                                          ? 0
             : detail::wallAt(f.solid, f.PL, p.position, first)  ? first
             : detail::wallAt(f.solid, f.PL, p.position, -first) ? -first
                                                                 : 0;
    p.wallInReach = 0;
    if (!p.onGround) {
        const auto here = detail::wallInReach(f.solid, f.PL, p.position, first);
        const auto across = detail::wallInReach(f.solid, f.PL, p.position, -first);
        p.wallInReach = here && (!across || *here <= *across) ? first : across ? -first : 0;
    }
    p.wallCoyoteSeconds = std::max(0.0, p.wallCoyoteSeconds - f.dt);
    if (p.wallInReach != 0) {
        p.lastWallSide = p.wallInReach;
        p.wallCoyoteSeconds = f.PL.wallCoyoteSeconds;
        p.jumpsMade = std::min(p.jumpsMade, 1);
        if (p.wallJumpSide == -p.wallInReach) {
            p.wallJumpSide = p.wallJumpsInRow = 0;
        }
    } else if (p.wall != 0 && p.wall != p.lastWallSide) {
        p.lastWallSide = p.wall;
        p.wallCoyoteSeconds = 0;
    }
}

// Falling so that the ground or a wall to jump off comes within `contactAheadSeconds`: found by these same
// rules, on a copy that is asked the same and no jump.
bool contactAhead(const Body& p, const Frame& f) {
    Body ahead = p;
    ahead.jumpBufferSeconds = ahead.aerialBufferSeconds = 0;
    Intent intent = f.intent;
    intent.jumpPressed = intent.aerialPressed = false;
    for (double t = 0; t < f.PL.contactAheadSeconds; t += f.dt) {
        step(ahead, f.dt, intent, f.level, f.model, f.walkCycle);
        if (ahead.onGround || ahead.wallInReach != 0) {
            return true;
        }
    }
    return false;
}

// Off the wall on side `side`: the same push every time, and less high each time in a row off one wall.
void jumpOffWall(Body& p, const Frame& f, int side) {
    const Params& PL = f.PL;
    p.wallJumpsInRow = p.wallJumpSide == side ? p.wallJumpsInRow + 1 : 1;
    p.wallJumpSide = side;
    const double keeps = p.wallJumpsInRow == 1   ? 1.0
                         : p.wallJumpsInRow == 2 ? PL.wallJumpSecondKeeps
                                                 : PL.wallJumpLaterKeeps;
    p.velocity = {-side * PL.wallJumpAwaySpeed, -PL.wallJumpUpSpeed * keeps};
    p.facing = -side;
    p.wallBackSeconds = PL.wallBackSeconds;
    p.jump.reset();
    p.aerialDirection = 0;
    p.slopeFlight = false;
    // For the animation: an aerial backward, away from the wall, turned to face the way it flies by
    // the time a wall across is reached.
    p.aerialStarted = AerialStart{-side, true, detail::wallAhead(f.solid, PL, p, -side, PL.wallAheadSeconds)};
    p.jumpsMade = 1;
    p.jumpBufferSeconds = 0;
    p.wallCoyoteSeconds = 0;
    p.wall = p.wallInReach = 0;
    ++p.wallJumpCount;
}

// A buffered jump, the first of these that is there: from the ground (or its coyote time) the jump's curve;
// off a wall in reach (or its coyote time) the ballistic push; in a fall, waiting for ground or a wall about
// to come; once in the air the double jump's curve; else it goes on waiting. From a crouch only where the
// character can stand.
void startJump(Body& p, const Frame& f) {
    const Params& PL = f.PL;
    const bool hop = f.intent.hopHeight > 0 && p.onGround && !p.climb && !p.slide;
    const bool grounded = p.onGround || p.coyoteSeconds > 0;
    if ((hop || p.jumpBufferSeconds > 0) && p.crouching && grounded &&
        !boxHits(f.solid, p.position, PL.width, PL.height)) {
        p.crouching = false;
    }
    if ((!hop && !(p.jumpBufferSeconds > 0)) || (p.crouching && grounded)) {
        return;
    }
    if (grounded) {
        if (hop) {
            p.jump.reset();
            p.velocity = {f.dir == 0 ? 0. : p.velocity.x, -std::sqrt(2 * PL.gravity * f.intent.hopHeight)};
        } else {
            p.jump = f.model.jumpCurves.start(JumpKind::Jump);
            p.velocity.y = 0;
        }
        p.jumpsMade = 1;
        p.jumpBufferSeconds = 0;
        p.coyoteSeconds = 0;
        p.onGround = false;
    } else if (p.wallCoyoteSeconds > 0) {
        jumpOffWall(p, f, p.lastWallSide);
    } else if (p.jumpsMade < 2 && !(p.velocity.y > 0 && contactAhead(p, f))) {
        p.jump = f.model.jumpCurves.start(JumpKind::Double);
        p.velocity.y = 0;
        p.jumpsMade = 2;
        p.jumpBufferSeconds = 0;
    }
}

// The vertical speed: a jump's curve while one runs (shrunk when the key is let go), gravity otherwise;
// sliding down a wall pressed against, facing away from it, braked to the slide's speed.
void verticalSpeed(Body& p, const Frame& f) {
    const Params& PL = f.PL;
    const JumpCurves& curves = f.model.jumpCurves;
    if (!f.intent.jumpHeld) {
        if (p.jump) {
            curves.release(*p.jump, PL.releaseKeeps);
        } else if (p.aerialDirection == 0 && p.velocity.y < -PL.ballisticJumpSpeed * PL.releaseKeeps) {
            p.velocity.y = -PL.ballisticJumpSpeed * PL.releaseKeeps;
        }
    }
    const std::optional<double> jv = p.jump ? curves.verticalSpeed(*p.jump, f.dt) : std::nullopt;
    if (!jv) {
        p.jump.reset();
    }
    p.velocity.y = jv ? *jv : std::min(PL.maxFallSpeed, p.velocity.y + PL.gravity * f.dt);
    p.wallSliding = p.wall != 0 && f.dir == p.wall && p.velocity.y > 0;
    if (p.wallSliding) {
        p.jump.reset();
        p.facing = -p.wall;
    }
    if (p.wallSliding && p.velocity.y > PL.wallSlideSpeed) {
        p.velocity.y = std::max(PL.wallSlideSpeed, p.velocity.y - (PL.wallFriction + PL.gravity) * f.dt);
    }
}

// Along x in moves of at most a unit; blocked on the ground, up a step of at most `stepUp` (not into
// ground too steep to climb).
void moveAlong(Body& p, const Frame& f, double boxHeight) {
    const Params& PL = f.PL;
    double dx = p.velocity.x * f.dt;
    while (std::abs(dx) > 1e-6) {
        const double s = sign(dx) * std::min(1.0, std::abs(dx));
        if (!detail::hit(f.solid, PL, p.position.x + s, p.position.y, boxHeight)) {
            p.position.x += s;
        } else {
            int up = 0;
            if (p.onGround && !p.steepWallAhead) {
                for (int k = 1; k <= PL.stepUp; ++k) {
                    const math::Vec2 there{p.position.x + s, p.position.y - k};
                    if (!detail::hit(f.solid, PL, there.x, there.y, boxHeight)) {
                        // (not up along a steep face, from which she would slide down again, unless it is the
                        // foot of a slope that is climbed and holds her: where `leaveOrKeepGround` would let
                        // her fall she would go up and down for as long as she runs against it)
                        const int side = s > 0 ? 1 : -1;
                        const bool stays = p.climb || !detail::steepFaceBeside(f.solid, PL, there, side) ||
                                           (detail::climbBeyond(f.solid, PL, there, side) &&
                                            detail::steepFaceUnder(f.solid, PL, there, boxHeight) == 0);
                        up = stays ? k : 0;
                        break;
                    }
                }
            }
            if (up != 0) {
                p.position.x += s;
                p.position.y -= up;
            } else {
                p.velocity.x = 0;
                break;
            }
        }
        dx -= s;
    }
}

// Down past a face too steep to stand on: aside, away from the rock, as far as the move down takes and a chip
// on the face stands out.
bool slipOffFace(Body& p, const Frame& f, double down, double boxHeight) {
    const int side = detail::steepFaceUnder(f.solid, f.PL, p.position, boxHeight);
    if (side == 0) {
        return false;
    }
    for (double aside = 0.25; aside <= 2.5; aside += 0.25) {
        if (!detail::hit(f.solid, f.PL, p.position.x - side * aside, p.position.y + down, boxHeight)) {
            p.position.x -= side * aside;
            p.position.y += down;
            return true;
        }
    }
    return false;
}

// Up past what stands out of the wall beside it: aside, away from the wall, as far as a chip stands out.
// (Else every chip of rough rock would end her rise.)
bool slipPastChip(Body& p, const Frame& f, double up, double boxHeight) {
    if (p.wallInReach == 0) {
        return false;
    }
    for (double aside = 0.25; aside <= 2.5; aside += 0.25) {
        const math::Vec2 there{p.position.x - p.wallInReach * aside, p.position.y + up};
        if (!detail::hit(f.solid, f.PL, there.x, there.y, boxHeight)) {
            p.position = there;
            return true;
        }
    }
    return false;
}

// Along y in moves of at most a unit: landing on what is below (not on a face too steep to stand on, which
// it slips down), the head against what is above.
void moveVertically(Body& p, const Frame& f, double boxHeight) {
    double dy = p.velocity.y * f.dt;
    while (std::abs(dy) > 1e-6) {
        const double s = sign(dy) * std::min(1.0, std::abs(dy));
        if (!detail::hit(f.solid, f.PL, p.position.x, p.position.y + s, boxHeight)) {
            p.position.y += s;
        } else if (s > 0 ? p.climb || !slipOffFace(p, f, s, boxHeight) : !slipPastChip(p, f, s, boxHeight)) {
            if (s > 0) {
                p.onGround = true;
                p.jumpsMade = 0;
                p.aerialDirection = 0;
            } else if (p.jump) {
                f.model.jumpCurves.bump(*p.jump);
            }
            p.velocity.y = 0;
            break;
        }
        dy -= s;
    }
}

// How fast a body that keeps to the ground ahead goes down, if that falls away as steeply as a slide; else 0.
double descentAlong(const Body& p, const Frame& f) {
    const Params& PL = f.PL;
    const double sx = sign(p.velocity.x);
    const double fall =
        -sx * detail::averageRiseDeg(f.solid, PL, p.position.x + sx * PL.slopeReach / 2, p.position.y);
    return std::abs(p.velocity.x) > 1 && fall >= PL.slideMinDeg
               ? std::abs(p.velocity.x) * std::tan(fall * pi / 180)
               : 0;
}

// Whether ground that takes her down at `descent`, units/s, falls away (a slope steeper than the ground
// behind) so fast that a flight would part from it by `leaveSlopeHeight`.
bool fliesOff(const Body& p, const Frame& f, double descent) {
    // The speed the flight would part from the slope with, against the speed the body has been going
    // down with on the ground (the ground under the box's back corner is not where it was going).
    const double dv = descent - p.groundDescentSpeed;
    return dv > 0 && dv * dv / (2 * f.PL.gravity) >= f.PL.leaveSlopeHeight;
}

// The ground gone from under a body that stood on it: it is kept on ground within a step-up below, or flies
// off, falling as it went along the ground behind.
void leaveOrKeepGround(Body& p, const Frame& f, double boxHeight) {
    const Params& PL = f.PL;
    if (fliesOff(p, f, descentAlong(p, f))) {
        p.velocity.y = p.groundDescentSpeed;
        p.slopeFlight = true;
        p.leftSlopeAtSpeed = true;
        return;
    }
    for (int k = 1; k <= PL.stepUp; ++k) {
        if (detail::hit(f.solid, PL, p.position.x, p.position.y + k, boxHeight)) {
            const math::Vec2 there{p.position.x, p.position.y + k - 1};
            if (!p.climb &&
                (detail::steepFaceUnder(f.solid, PL, there, boxHeight) != 0 ||
                 detail::overSteepEdge(f.solid, PL, there, k - 1, p.velocity.x * f.dt, boxHeight))) {
                return; // off a wall, or over its top: she falls beside it
            }
            p.position.y = there.y;
            p.onGround = true;
            p.velocity.y = 0;
            p.jumpsMade = 0;
            break;
        }
    }
}

// Look up the face only when she actually ran into it. A useful lip has space for both feet
// and a clear way up *and* across. The side of a thin shelf can be above the bottom of the box.
void catchLedge(Body& p, const Frame& f) {
    const Params& pl = f.PL;
    const int side = f.dir;
    if (!f.intent.grabLedge || side == 0 || side == p.releasedLedgeSide || p.onGround || p.crouching ||
        p.velocity.y < 0 || p.velocity.x != 0 || f.intent.holdFacing || p.wallBackSeconds > 0) {
        return;
    }
    const double half = pl.width / 2, reach = pl.height * 1.08;
    const double lipX = p.position.x + side * (half + 1);
    const double highest = p.position.y - reach;
    if (f.solid(lipX, highest)) {
        return;
    }
    double y = highest;
    while (y < p.position.y && !f.solid(lipX, y)) {
        y += 1;
    }
    if (y >= p.position.y) {
        return;
    }
    const auto top = detail::surfaceAt(f.solid, lipX, y, 2, 0);
    if (!top || *top < highest || *top >= p.position.y) {
        return;
    }
    // A chipped but nearly level top is fine. Reject a spike, a steep slope and a narrow post.
    double floor = *top;
    for (double dx = 1; dx <= pl.width; dx += 1) {
        const auto under = detail::surfaceAt(f.solid, lipX + side * dx, *top, 2, 2);
        if (!under || std::abs(*under - *top) > 1.5) {
            return;
        }
        floor = std::min(floor, *under);
    }
    floor -= .02; // Keep the box outside the last interval of the surface probe.
    const math::Vec2 stand{lipX + side * half, floor};
    if (stand.x - half < f.level.bounds.left || stand.x + half > f.level.bounds.right ||
        floor - pl.height < f.level.bounds.top) {
        return;
    }
    // Sweep the box up and across so a low ceiling or an overhang blocks the pull-up.
    for (double up = p.position.y; up > floor; up -= 1) {
        if (detail::hit(f.solid, pl, p.position.x, up, pl.height)) {
            return;
        }
    }
    for (double dx = 0; dx < pl.width + 1; dx += 1) {
        if (detail::hit(f.solid, pl, p.position.x + side * dx, floor, pl.height)) {
            return;
        }
    }
    if (boxHits(f.solid, stand, pl.width, pl.height) ||
        !boxHits(f.solid, {stand.x, stand.y + 1}, pl.width, pl.height)) {
        return;
    }
    p.ledge = Ledge{.edge = {lipX, *top},
                    .from = p.position,
                    .stand = stand,
                    .side = side,
                    .duration = .31 + .28 * (p.position.y - floor) / reach};
    p.facing = side;
    p.velocity = {};
    p.jump.reset();
    p.aerialDirection = 0;
    p.aerialStarted.reset();
    p.slopeFlight = p.leftSlopeAtSpeed = false;
    p.wall = p.wallInReach = 0;
    p.wallSliding = false;
    p.wallCoyoteSeconds = p.coyoteSeconds = 0;
    p.jumpBufferSeconds = p.aerialBufferSeconds = 0;
}

// Pull vertically until the box clears the lip. Transfer the weight only then.
// Releasing the direction completes the move. Back or down lets go before the transfer.
bool pullUp(Body& p, const Frame& f) {
    Ledge& ledge = *p.ledge;
    constexpr double transfer = .58;
    if (ledge.elapsed < transfer * ledge.duration &&
        (!f.intent.grabLedge || f.dir == -ledge.side || f.intent.jumpPressed)) {
        p.releasedLedgeSide = ledge.side;
        p.lastWallSide = ledge.side;
        p.wallCoyoteSeconds = f.PL.wallCoyoteSeconds;
        p.ledge.reset();
        p.velocity = {};
        return false;
    }
    p.jumpBufferSeconds = std::max(0., p.jumpBufferSeconds - f.dt);
    p.aerialBufferSeconds = std::max(0., p.aerialBufferSeconds - f.dt);
    ledge.elapsed = std::min(ledge.duration, ledge.elapsed + f.dt);
    const double u = ledge.elapsed / ledge.duration;
    const math::Vec2 to{
        math::lerp(ledge.from.x, ledge.stand.x, math::smoothstep((u - transfer) / (1 - transfer))),
        math::lerp(ledge.from.y, ledge.stand.y, math::smoothstep((u - .14) / (transfer - .14)))};
    if (boxHits(f.solid, to, f.PL.width, f.PL.height) || !f.solid(ledge.edge.x, ledge.edge.y + .5)) {
        p.ledge.reset();
        p.velocity = {};
        return false;
    }
    p.velocity = (to - p.position) * (1 / f.dt);
    p.position = to;
    p.drawnBelow = p.drawnLag = p.drawnLagSpeed = 0;
    if (u >= 1) {
        p.ledge.reset();
        p.velocity = {};
        p.onGround = true;
        p.jumpsMade = 0;
        p.wallJumpSide = p.wallJumpsInRow = 0;
        p.lastWallSide = 0;
    }
    return true;
}

// Where she is drawn: on the ground under her middle while she stands, where the box is in the air. What that
// place jumps by beyond the way she goes - a step, a landing on a slope, the box's whole units - fades.
void drawnHeight(Body& p, const Frame& f, math::Vec2 from, bool stood) {
    const double omega = p.onGround ? 28 : 20; // (off a steep slope she comes up to the box by and by)
    const double before = p.drawnBelow - p.drawnLag;
    detail::DrawnGround ground;
    if (p.onGround) {
        ground = detail::drawnGround(f.solid, f.PL, p.position.x, p.position.y);
        // (not down what she is about to fly off, the box's back corner still on its edge)
        if (fliesOff(p, f, std::max(descentAlong(p, f), -ground.rise * p.velocity.x))) {
            ground = {};
        }
    }
    const double moved = p.position.y - from.y;
    const double expected = stood && p.onGround ? (from.x - p.position.x) * ground.rise : moved;
    double jump = moved + ground.below - before - expected;
    // (on level ground the box comes down the last unit of a landing by itself)
    constexpr double level = 0.01;
    if (std::abs(ground.rise) < level && std::abs(jump) <= 1) {
        jump = 0;
    }
    const math::Spring lag = math::springStep({p.drawnLag - jump, p.drawnLagSpeed}, 0, omega, 1, f.dt);
    p.drawnLag = lag.x;
    p.drawnLagSpeed = lag.v;
    p.drawnBelow = ground.below + lag.x;
}
} // namespace

bool boxHits(SolidQuery solid, math::Vec2 bottomCentre, double width, double height) {
    // The box is closed on its left and top and open, by 0.01, on its right and bottom: standing on a
    // floor or beside a wall is not inside it.
    const double x0 = bottomCentre.x - width / 2;
    const double x1 = bottomCentre.x + width / 2 - 0.01;
    const double y0 = bottomCentre.y - height;
    const double y1 = bottomCentre.y - 0.01;
    for (double yy = y0; yy < y1; yy += 0.9) {
        if (solid(x0, yy) || solid(x1, yy)) {
            return true;
        }
    }
    for (double xx = x0; xx < x1; xx += 0.9) {
        if (solid(xx, y0) || solid(xx, y1)) {
            return true;
        }
    }
    return solid(x1, y1) || solid(x0, y1);
}

void push(Body& body, math::Vec2 change) {
    if (change.x != 0) {
        body.velocity.x += change.x;
        body.climbBaseSpeed.reset(); // (a climb goes on with the speed it has now)
    }
    if (change.y != 0 && !body.onGround && !body.wallSliding) {
        body.velocity.y += change.y;
        if (body.jump) {
            body.jump->push += change.y;
        }
    }
}

void place(Body& body, const Params& params, const Level& level, math::Vec2 at) {
    const double x =
        math::clamp(at.x, level.bounds.left + params.width / 2, level.bounds.right - params.width / 2);
    const double highest = level.bounds.top + (params.height + 1);
    double y = math::clamp(at.y, highest, level.bounds.bottom - 1);
    while (y > highest && detail::hit(level.solid, params, x, y, params.height)) {
        y -= 1;
    }
    body.position = {x, y};
    body.drawnBelow = body.drawnLag = body.drawnLagSpeed = 0;
    body.velocity = {0, 0};
    body.jump.reset();
    body.climbBaseSpeed.reset();
    body.climbPhase = 0;
    body.onGround = false;
    body.jumpsMade = 1;
    body.coyoteSeconds = 0;
    body.jumpBufferSeconds = 0;
    body.wall = body.wallInReach = 0;
    body.lastWallSide = 0;
    body.wallCoyoteSeconds = 0;
    body.ledge.reset();
    body.releasedLedgeSide = 0;
    body.wallSliding = false;
    body.wallJumpSide = body.wallJumpsInRow = 0;
    body.wallBackSeconds = 0;
    body.climb.reset();
    body.steepWallAhead = false;
    body.slide.reset();
    body.crouching = false;
    body.facingAfter.reset();
}

void step(Body& p, double dt, const Intent& intent, const Level& level, const Model& model,
          WalkCycleQuery walkCycle) {
    const Params& PL = model.params;
    // What was asked for since the last step starts its buffer.
    if (intent.jumpPressed) {
        p.jumpBufferSeconds = PL.jumpBufferSeconds;
    }
    if (intent.aerialPressed) {
        p.aerialBufferSeconds = PL.jumpBufferSeconds;
    }

    // She faces the way that is asked; off a wall she does not look back at it at once. A facing that is held
    // is put back at the end: until then the step works with the one she would have.
    const int heldFacing = p.facing;
    p.facing = p.facingAfter.value_or(p.facing);
    p.facingAfter.reset();
    const int dir = (intent.move > 0 ? 1 : 0) - (intent.move < 0 ? 1 : 0);
    p.wallBackSeconds = std::max(0.0, p.wallBackSeconds - dt);
    if (dir != 0 && !(p.wallBackSeconds > 0 && dir == p.wallJumpSide)) {
        p.facing = dir;
    }
    const Frame f{dt, intent, level, level.solid, model, PL, walkCycle, dir};

    if (p.ledge && pullUp(p, f)) {
        p.facing = p.ledge ? p.ledge->side : heldFacing;
        return;
    }

    // Steep ground under or ahead of the box: a climb, else a slide.
    const bool wasClimb = p.climb.has_value();
    const bool wasSlide = p.slide.has_value();
    const math::Vec2 from = p.position;
    p.climb = detail::climbOf(p, PL, f.solid, dir);
    if (p.climb) {
        p.slide.reset();
    } else {
        p.slide = detail::slideOf(p, PL, f.solid, dir);
        if (p.slide && !wasSlide && fliesOff(p, f, descentAlong(p, f))) {
            p.slide.reset(); // (still on the edge: the slide begins where she lands)
        }
        p.climbBaseSpeed.reset();
    }

    // The box for this step: the crouched one or the standing one.
    updateCrouch(p, f);
    const double boxHeight = p.crouching ? PL.crouchHeight : PL.height;
    const bool low = (p.crouching || p.crouchAsked) && p.onGround;

    // The horizontal speed.
    if (p.slide) {
        slideSpeed(p, f, wasSlide);
    } else if (p.climb) {
        climbSpeed(p, f, wasClimb);
    } else {
        levelSpeed(p, f, low);
    }

    // Jumps, the aerial and the wall.
    p.coyoteSeconds = p.onGround ? PL.coyoteSeconds : std::max(0.0, p.coyoteSeconds - dt);
    p.jumpBufferSeconds = std::max(0.0, p.jumpBufferSeconds - dt);
    startAerial(p, f);
    findWall(p, f);
    startJump(p, f);
    verticalSpeed(p, f);

    // The move, x then y.
    moveAlong(p, f, boxHeight);
    const bool was = p.onGround;
    p.onGround = false;
    const double falling = p.velocity.y;
    moveVertically(p, f, boxHeight);
    if (was && !p.onGround && p.velocity.y >= 0) {
        leaveOrKeepGround(p, f, boxHeight);
    }
    if (p.onGround) {
        p.slopeFlight = false;
        p.jump.reset();
        p.wallJumpSide = p.wallJumpsInRow = 0;
        p.wallBackSeconds = 0;
    }

    // The speed the box goes down with along the ground, smoothed over about 0.03 s (the moves come in
    // whole units). Landing on a slope she goes on down it: she fell as fast.
    p.groundDescentSpeed =
        p.onGround && was
            ? p.groundDescentSpeed + (std::max(0.0, (p.position.y - from.y) / dt) - p.groundDescentSpeed) *
                                         (1 - std::exp(-dt / 0.03))
        : p.onGround ? std::min(std::max(falling, 0.0), descentAlong(p, f))
                     : 0.0;
    p.position.x =
        math::clamp(p.position.x, level.bounds.left + PL.width / 2, level.bounds.right - PL.width / 2);
    if (p.onGround || p.velocity.y < 0) {
        p.releasedLedgeSide = 0;
    } else if (!was) {
        catchLedge(p, f);
    }
    drawnHeight(p, f, from, was);

    p.facingAfter = intent.holdFacing ? std::optional(p.facing) : std::nullopt;
    if (intent.holdFacing) {
        p.facing = heldFacing;
    }
}

} // namespace prkos::platformer
