#include "ground.hpp"

#include "prkos/collision/surface.hpp"
#include "prkos/math/easing.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::platformer::detail {
namespace {
constexpr double pi = std::numbers::pi;
}

std::optional<double> surfaceAt(collision::SolidQuery solid, double x, double yNear, double up, double down) {
    const auto q = collision::surfaceOnLine(solid, {x, yNear}, {0, -1}, up, down);
    return q ? std::optional<double>(q->y) : std::nullopt;
}

std::optional<double> riseDeg(collision::SolidQuery solid, double xa, double xb, double y) {
    const auto ga = surfaceAt(solid, xa, y, 40, 40);
    const auto gb = surfaceAt(solid, xb, y, 40, 40);
    if (!ga || !gb) {
        return std::nullopt;
    }
    return std::atan2(*ga - *gb, std::abs(xb - xa)) * 180 / pi;
}

std::optional<double> fallRunDeg(collision::SolidQuery solid, double x0, int s, int n, double y) {
    const auto start = surfaceAt(solid, x0, y, 40, 40);
    if (!start) {
        return std::nullopt;
    }
    const double y0 = *start;
    double yy = y0;
    for (int k = 2; k <= n; k += 2) {
        const auto g = surfaceAt(solid, x0 + k * s, yy, 20, 20);
        // 3.73 = tan 75 degrees: more than that down over a 2 unit step is a drop.
        if (!g || *g - yy > 2 * 3.73) {
            return std::nullopt;
        }
        yy = *g;
    }
    return std::atan2(yy - y0, n) * 180 / pi;
}

bool hit(collision::SolidQuery solid, const Params& params, double x, double y, double height) {
    return boxHits(solid, {x, y}, params.width, height != 0 ? height : params.height);
}

bool wallAt(collision::SolidQuery solid, const Params& params, math::Vec2 position, int s) {
    const double xw = position.x + s * (params.width / 2 + 1);
    for (const double f : {0.5, 0.7, 0.9}) {
        if (!solid(xw, position.y - params.height * f)) {
            return false;
        }
    }
    return true;
}

std::optional<double> wallAhead(collision::SolidQuery solid, const Params& params, const Body& body, int s,
                                double seconds) {
    double x = body.position.x;
    double y = body.position.y;
    double vy = body.velocity.y;
    const double h = 1.0 / 120;
    for (double t = h; t <= seconds + 1e-9; t += h) {
        vy = std::min(params.maxFallSpeed, vy + params.gravity * h);
        x += body.velocity.x * h;
        y += vy * h;
        if (vy > 0 && solid(x, y + 1)) {
            return std::nullopt;
        }
        if (wallAt(solid, params, {x, y}, s)) {
            return t;
        }
    }
    return std::nullopt;
}

std::optional<ClimbContact> climbOf(Body& p, const Params& PL, collision::SolidQuery solid, int dir) {
    p.steepWallAhead = false;
    if (!p.onGround) {
        return std::nullopt;
    }
    const auto ok = [&](const std::optional<double>& a) {
        return a && *a >= PL.climbMinDeg && *a <= PL.climbMaxDeg;
    };
    const double x = p.position.x;
    const double y = p.position.y;
    // Under the box: pressing up the slope, or already climbing it and letting go (holding on).
    for (const int s : {1, -1}) {
        const bool go = p.climb && p.climb->side == s;
        if (dir != s && !(go && dir == 0)) {
            continue;
        }
        const auto u0 = riseDeg(solid, x - 8 * s, x, y);
        const auto u1 = riseDeg(solid, x, x + 8 * s, y);
        if (ok(u0) && ok(u1)) {
            return ClimbContact{s, (*u0 + *u1) / 2};
        }
        // Going on while the slope is still under the character, 20 units either way: over its top
        // until the feet are up, at its foot until the character has stepped back from it.
        if (go) {
            for (const auto& a : {u0, u1, riseDeg(solid, x - 20 * s, x - 10 * s, y),
                                  riseDeg(solid, x + 10 * s, x + 20 * s, y)}) {
                if (ok(a)) {
                    return ClimbContact{s, *a};
                }
            }
        }
    }
    if (dir == 0) {
        return std::nullopt;
    }
    // Just ahead of the box: two lengths of 5 units (a step's front is steep over the first only).
    const double f = x + dir * PL.width / 2;
    const auto a0 = riseDeg(solid, f + dir, f + 6 * dir, y);
    const auto a1 = riseDeg(solid, f + 6 * dir, f + 11 * dir, y);
    if (ok(a0) && ok(a1)) {
        return ClimbContact{dir, (*a0 + *a1) / 2};
    }
    p.steepWallAhead = a0 && a1 && *a0 > PL.climbMaxDeg && *a1 > PL.climbMaxDeg;
    return std::nullopt;
}

std::optional<SlideContact> slideOf(const Body& p, const Params& PL, collision::SolidQuery solid, int dir) {
    if (!p.onGround) {
        return std::nullopt;
    }
    for (const int s : {1, -1}) {
        if (dir == -s) {
            continue; // pressing against it: no slide
        }
        const bool go = p.slide && p.slide->side == s;
        if (!(p.velocity.x * s > 1) && !go && dir != s) {
            continue; // neither moving down it, nor sliding already, nor pressing down it
        }
        const auto under = fallRunDeg(solid, p.position.x - 6 * s, s, 12, p.position.y);
        const auto ahead = fallRunDeg(solid, p.position.x + 2 * s, s, 10, p.position.y);
        if (!under) {
            continue;
        }
        // To start: steep under the box and ahead of it. To go on: 5 degrees less under it, or ahead.
        const bool steepAhead = ahead && *ahead >= PL.slideMinDeg;
        if ((*under >= PL.slideMinDeg && steepAhead) ||
            (go && (*under >= PL.slideMinDeg - 5 || steepAhead))) {
            return SlideContact{s, std::max(*under, ahead ? *ahead : *under), 0};
        }
    }
    return std::nullopt;
}

ClimbRate climbRate(const Body& p, const Model& model, WalkCycleQuery walkCycle) {
    const Params& PL = model.params;
    const ClimbRhythm& rhythm = model.climbRhythm;
    const double u = *p.climbBaseSpeed / unitsPerMetre;
    const ClimbRhythm::Cycle cy = rhythm.cycle(u, PL.climbSpeed / unitsPerMetre, p.climbLegRoomCm);
    const double kA = p.climbShare;
    // The walk's part: at the speed along the ground under the character's body (the animation's angle
    // there, at most 70 degrees), at most 3 m/s.
    const double vp = std::min(3.0, u * std::cos(p.climb->angleDeg * pi / 180) /
                                        std::cos(std::min(70.0, p.climbGroundAngleDeg) * pi / 180));
    const WalkCycle g = walkCycle(vp);
    const double duty = g.duty + (rhythm.params().duty - g.duty) * kA;
    double f = (1 - kA) * g.frequencyHz + kA * cy.frequencyHz;
    double Lc = f > 1e-6 ? vp * 100 / f : 1 / ((1 - kA) / g.lengthCm + kA / cy.lengthCm);
    // The walk's steps too are no longer than the leg's room, from the slope's foot on over the first
    // third of the climb's share (on the level the room is wide, and steps cut to it at the hand-over
    // would quicken in one frame).
    if (p.climbLegRoomCm && kA > 0) {
        const double dS = duty + (rhythm.ahead(0, duty) - duty) * kA;
        const double Lr = std::max(15.0, *p.climbLegRoomCm - 16) / std::max(0.05, dS);
        if (Lr < Lc) {
            Lc += (Lr - Lc) * math::smoothstep(kA / 0.3);
            f = vp * 100 / Lc;
        }
    }
    return {u, kA, Lc, f, duty};
}

} // namespace prkos::platformer::detail
