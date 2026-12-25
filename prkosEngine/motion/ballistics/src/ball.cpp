#include "prkos/motion/ballistics/ball.hpp"

#include "prkos/collision/surface.hpp"
#include "prkos/schrodinger/impact.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::ballistics {
using math::Vec2;

Ball makeBall(Vec2 position, Vec2 velocity) {
    Ball ball;
    ball.position = position;
    ball.velocity = velocity;
    return ball;
}

void step(Ball& b, double dt, collision::SolidQuery solid, const BallParams& P,
          std::vector<Bounce>* bounces) {
    if (b.atRest || !(dt > 0)) {
        return;
    }
    b.ageSeconds += dt;
    const int n =
        std::max(1, static_cast<int>(std::ceil((std::hypot(b.velocity.x, b.velocity.y) + P.gravity * dt) *
                                               dt / P.maxSubstep)));
    const double h = dt / n;
    for (int i = 0; i < n && !b.atRest; ++i) {
        // Gravity, the rolling's slowing, the turn.
        b.velocity.y += P.gravity * h;
        if (b.rolling) {
            const double s = std::hypot(b.velocity.x, b.velocity.y);
            const double ns = std::max(0.0, s - P.rollDeceleration * h);
            if (s > 1e-9) {
                b.velocity.x *= ns / s;
                b.velocity.y *= ns / s;
            }
        }
        b.rotationRad += b.spinRadPerSecond * h;

        // Where it would be, and whether the ball (not its centre: its leading point, and falling its
        // lowest) is in the level there.
        const double nx = b.position.x + b.velocity.x * h;
        const double ny = b.position.y + b.velocity.y * h;
        const double speed = std::hypot(b.velocity.x, b.velocity.y);
        const double sp = speed != 0 ? speed : 1;
        const Vec2 u{b.velocity.x / sp, b.velocity.y / sp};
        bool found = false;
        Vec2 hit;
        Vec2 back;
        const Vec2 probes[2] = {u, {0, 1}};
        const int probeCount = b.velocity.y > 0 ? 2 : 1;
        for (int k = 0; k < probeCount; ++k) {
            const Vec2 d = probes[k];
            if (solid(nx + d.x * P.radius, ny + d.y * P.radius)) {
                hit = {nx + d.x * P.radius, ny + d.y * P.radius};
                back = {-d.x, -d.y};
                found = true;
                break;
            }
        }
        if (!found && solid(nx, ny)) {
            hit = {nx, ny};
            back = {-u.x, -u.y};
            found = true;
        }
        if (!found) {
            b.position = {nx, ny};
            if (b.rolling && !solid(nx, ny + P.radius + 0.6)) {
                b.rolling = false; // rolled off an edge
            }
            continue;
        }

        // Into the level: the surface back along the way in, and its normal (toward where it came from).
        const auto S = collision::surfaceAlong(solid, hit, back, 6, 6);
        Vec2 nrm = S ? S->normal : back;
        if (nrm.x * back.x + nrm.y * back.y < 0.05) {
            nrm = back;
        }
        const double vn = b.velocity.x * nrm.x + b.velocity.y * nrm.y;
        const double tx = b.velocity.x - vn * nrm.x;
        const double ty = b.velocity.y - vn * nrm.y;
        const double out = vn < 0 ? -vn * P.restitution : 0;
        // Its turn when rolling along the surface: the speed along it over the radius, clockwise on the
        // screen (y down) going with the surface's tangent n x z.
        const double wRoll = (tx * -nrm.y + ty * nrm.x) / P.radius;
        if (out < P.rollBelowSpeed) {
            b.velocity = {tx, ty};
            b.rolling = true;
            b.spinRadPerSecond = wRoll;
        } else {
            b.velocity = schrodinger::bounced(b.velocity, nrm, P.restitution, 1 - P.surfaceLoss);
            b.rolling = false;
            ++b.bounces;
            b.spinRadPerSecond = (b.spinRadPerSecond + wRoll) / 2;
            if (bounces) {
                bounces->push_back({hit, -vn});
            }
        }
        // Out of the level by its radius along the normal; still in it (a corner): back where it was.
        const Vec2 q = S ? S->point : b.position;
        double x = q.x + nrm.x * (P.radius + 0.05);
        double y = q.y + nrm.y * (P.radius + 0.05);
        if (solid(x, y)) {
            x = b.position.x;
            y = b.position.y;
        }
        b.position = {x, y};
        if (b.rolling && std::hypot(b.velocity.x, b.velocity.y) < P.stopBelowSpeed) {
            b.velocity = {0, 0};
            b.spinRadPerSecond = 0;
            b.atRest = true;
        }
    }
}

BallPath predictPath(const Ball& ball, double seconds, double dt, collision::SolidQuery solid,
                     const BallParams& params, std::optional<int> maxBounces) {
    Ball b = ball;
    BallPath path;
    path.points.push_back(b.position);
    std::vector<Bounce> hits;
    for (double t = 0; t < seconds && !b.atRest; t += dt) {
        hits.clear();
        step(b, dt, solid, params, &hits);
        for (const Bounce& e : hits) {
            path.bounces.push_back({e.point, static_cast<int>(path.points.size())});
        }
        path.points.push_back(b.position);
        if (maxBounces && static_cast<int>(path.bounces.size()) >= *maxBounces) {
            break;
        }
    }
    if (b.atRest) {
        path.rest = b.position;
    }
    return path;
}

} // namespace prkos::ballistics
