#include "ledge.hpp"

#include "ground.hpp"
#include "prkos/math/easing.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::platformer::detail {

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
    const auto top = surfaceAt(f.solid, lipX, y, 2, 0);
    if (!top || *top < highest || *top >= p.position.y) {
        return;
    }
    // A chipped but nearly level top is fine. Reject a spike, a steep slope and a narrow post.
    double floor = *top;
    for (double dx = 1; dx <= pl.width; dx += 1) {
        const auto under = surfaceAt(f.solid, lipX + side * dx, *top, 2, 2);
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
        if (hit(f.solid, pl, p.position.x, up, pl.height)) {
            return;
        }
    }
    for (double dx = 0; dx < pl.width + 1; dx += 1) {
        if (hit(f.solid, pl, p.position.x + side * dx, floor, pl.height)) {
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

} // namespace prkos::platformer::detail
