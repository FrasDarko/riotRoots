// The check on what the generators pose: the character stays with her box. Every generator keeps springs,
// feet and hand-overs of its own, made for ground a body can stand on; on ground that is none (a ledge
// narrower than a foot, a wall's foot) one of them can run away, and what it leaves goes on into the next.
// Here it ends: a pelvis further from the box than any pose has it starts the generators afresh, and a jump
// in one frame that the box did not make is spread over the next ones.
#include "state.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::animator::detail {
namespace {

/// The furthest the pelvis gets from where it is when she stands in the box, units (2.2 m): at the upright
/// foot of a hill she climbs, with the box against it half a width ahead of her, it is 2 m lower.
constexpr double farthest = 55;
/// The fastest the pelvis moves against the box, units/s (12 m/s), and what a frame allows besides.
constexpr double fastest = 300;
constexpr double allowance = 1;
/// How fast a jump taken out comes back in: its time constant, s.
constexpr double slipSeconds = 0.06;

biped::Pose standingInBox(const Context& c) {
    biped::Pose standing;
    standing.joints = c.stand;
    standing.yawDeg = c.S.yaw;
    return biped::grounded(c.body, standing, c.x, c.y, c.opts);
}

bool withBox(const biped::Pose& pose, const biped::Pose& standing) {
    const math::Vec3 off = pose.root - standing.root;
    // (written so that a root that is not a number is not with the box)
    return off.x * off.x + off.y * off.y <= farthest * farthest && std::isfinite(pose.root.z);
}

void startAfresh(Context& c) {
    State& S = c.S;
    S.brake.reset();
    S.absorb.reset();
    S.anchors.reset();
    S.settle = {};
    S.handover = Handover::None;
    S.handoverT.reset();
    S.carry.reset();
    S.ubBlend.reset();
    S.lastPose.reset();
    S.prev2.reset();
    S.lastFeet.reset();
    S.spinC.reset();
    S.rollChain = false;
    S.idle = {};
    S.gait = {};
    S.roll = {};
    S.wall = {};
    S.climb = {};
    S.slide = {};
    S.cart = {};
    S.air = {};
    S.offT = 0;
    c.brake.reset();
    c.gin.brake.reset();
    if (c.p.onGround) {
        S.mode = Move::Idle; // the next frame's hand-overs go on from here: to the gait, the climb, the slide
    } else {
        S.mode = Move::Air;
        S.jumps = c.p.jumpsMade;
        biped::AirStartInput in;
        in.kind = biped::AirKind::Fall;
        biped::airStart(c.body, c.tu(), S.air, in);
    }
}

} // namespace

biped::Pose saneOrAfresh(Context& c, const biped::Pose& pose) {
    const biped::Pose standing = standingInBox(c);
    if (withBox(pose, standing)) {
        return pose;
    }
    const std::optional<biped::Pose> last = c.S.lastPose;
    startAfresh(c);
    c.out.restarted = true;
    const biped::Pose fresh = generate(c);
    // (from where she was drawn last, if that was with the box: `keepWithBox` eases the rest)
    if (last && std::isfinite(last->root.x) && std::isfinite(last->root.y)) {
        c.S.lastPose = last;
    }
    return withBox(fresh, standing) ? fresh : standing;
}

void keepWithBox(Context& c, biped::Pose& pose) {
    State& S = c.S;
    if (!S.lastPose) {
        S.slip = {};
        return;
    }
    const math::Vec2 last{S.lastPose->root.x, S.lastPose->root.y};
    const math::Vec2 box{c.x - S.lastX, c.y - S.lastY};
    const double box2 = box.x * box.x + box.y * box.y;
    // Anything between staying where it was and going with the box is the generators' business (a step up is
    // followed by springs): the nearest such place to `at`.
    const auto expected = [&](math::Vec2 at) {
        const double t =
            box2 > 0 ? std::clamp(((at.x - last.x) * box.x + (at.y - last.y) * box.y) / box2, 0.0, 1.0) : 0.0;
        return math::Vec2{last.x + box.x * t, last.y + box.y * t};
    };
    const double most = fastest * c.dt + allowance;
    const auto jumps = [&](math::Vec2 at) {
        const math::Vec2 to = expected(at);
        return std::hypot(at.x - to.x, at.y - to.y) > most;
    };
    const math::Vec2 root{pose.root.x, pose.root.y};
    const double left = std::exp(-c.dt / slipSeconds);
    S.slip = {S.slip.x * left, S.slip.y * left};
    if (S.slip.x * S.slip.x + S.slip.y * S.slip.y < 1e-4) {
        S.slip = {};
    }
    if (jumps({root.x + S.slip.x, root.y + S.slip.y})) {
        // (a generator that took over from the last pose as drawn has the slip in it already)
        const math::Vec2 to = expected(root);
        S.slip = jumps(root) ? math::Vec2{to.x - root.x, to.y - root.y} : math::Vec2{};
    }
    pose.root.x += S.slip.x;
    pose.root.y += S.slip.y;
}

} // namespace prkos::animator::detail
