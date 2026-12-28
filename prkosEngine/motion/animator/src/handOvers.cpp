// The hand-overs between generators: which one poses the character, how each starts and ends, and what
// it takes over from the last one (ankles, phases, the pelvis, the landing's absorption).
#include "prkos/motion/biped/roll.hpp"
#include "prkos/motion/platformer/step.hpp"
#include "state.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace prkos::animator::detail {
namespace {

using biped::Side;

constexpr std::uint32_t legBonesOf(Side s) {
    return s == Side::Right
               ? (bit(biped::ThighR) | bit(biped::ShankR) | bit(biped::FootR) | bit(biped::ToesR))
               : (bit(biped::ThighL) | bit(biped::ShankL) | bit(biped::FootL) | bit(biped::ToesL));
}

std::optional<double> lastXOf(const State& S) {
    return S.lastPose ? std::optional<double>(S.lastX) : std::nullopt;
}
std::optional<double> lastYOf(const State& S) {
    return S.lastPose ? std::optional<double>(S.lastY) : std::nullopt;
}

UpperBlend upperBlend(const State& S, std::uint32_t ids, Move mode, double T) {
    UpperBlend b;
    b.from = S.lastPose.value_or(biped::Pose{});
    b.ids = ids;
    b.mode = mode;
    b.T = T;
    return b;
}

// Common to the starts that drop the stop's and the landing's absorption, the carry and the hand-over.
void clearTransients(State& S) {
    S.brake.reset();
    S.absorb.reset();
    S.carry.reset();
    S.handover = Handover::None;
}
void clearFeet(State& S) {
    S.anchors.reset();
    S.settle = {};
}

biped::AirStartInput airStartFrom(const Context& c, biped::AirKind kind, double run) {
    biped::AirStartInput in;
    in.kind = kind;
    in.prevPose = c.S.lastPose;
    in.prevX = lastXOf(c.S);
    in.prevY = lastYOf(c.S);
    in.run = run;
    return in;
}

// An aerial has started that is not followed yet.
bool aerialCue(const Context& c) {
    return c.p.aerialStarted && c.p.aerialCount != c.S.seen.aerials;
}

// The wall: the slide while the physics slides; off it by a wall jump (a take-off), letting go (a fall) or
// the ground.
void handOverWall(Context& c) {
    State& S = c.S;
    const platformer::Body& p = c.p;
    // ground <-> air: a jump at once, a fall off a ledge after 0.06 s (not every bump in the floor)
    S.offT = p.onGround ? 0 : S.offT + c.dt;
    const bool wallJumped = !S.wallJumps || *S.wallJumps != p.wallJumpCount;
    S.wallJumps = p.wallJumpCount;
    // A wall across too near for the aerial's turn (a chimney): the plain take-off.
    if (aerialCue(c) && p.aerialStarted->backward && p.aerialStarted->wallSeconds &&
        *p.aerialStarted->wallSeconds < c.tu().cart.tFlip) {
        S.seen.aerials = p.aerialCount;
    }
    if (p.wallSliding && !p.onGround && S.mode != Move::Wall) {
        S.ubBlend = upperBlend(S, upperBones, Move::Wall, 0.1);
        S.mode = Move::Wall;
        clearTransients(S);
        std::optional<biped::WallEntry> entry;
        if (S.lastPose) {
            const double sp = residualSpin(*S.lastPose);
            entry = biped::WallEntry{*S.lastPose, S.lastX, S.lastY, sp,
                                     0.08 + 0.12 * std::abs(sp) / std::numbers::pi};
        }
        biped::wallStart(S.wall, entry);
        S.spinC.reset();
    } else if (S.mode == Move::Wall && !p.onGround && (wallJumped || !p.wallSliding) && !aerialCue(c)) {
        biped::airStart(c.body, c.tu(), S.air,
                        airStartFrom(c, wallJumped ? biped::AirKind::Wall : biped::AirKind::Fall, 0));
        S.mode = Move::Air;
        S.jumps = p.jumpsMade;
    } else if (S.mode == Move::Wall && p.onGround) {
        // Down the wall to the ground: the feet step off it onto their standing places.
        const Feet tf = tplFeet(c);
        const biped::Solved ra = biped::solve(c.body, S.lastPose.value_or(biped::Pose{}), c.opts);
        for (const Side s : biped::sides) {
            S.settle[biped::index(s)] = biped::IdleSettle{ra.bones[biped::sided(biped::ShankR, s)].end,
                                                          -static_cast<double>(biped::index(s)) * 0.06, 0.2};
        }
        S.ubBlend = upperBlend(S, upperBones, Move::Idle, 0.15);
        S.mode = Move::Idle;
        S.anchors = tf;
        S.handover = Handover::Yes;
    }
    if (S.mode == Move::Air && wallJumped && !aerialCue(c)) {
        biped::airStart(c.body, c.tu(), S.air, airStartFrom(c, biped::AirKind::Wall, 0));
    }
}

// Off a slope at speed she tucks into a roll at once and rolls on down the slope.
void handOverSlopeOff(Context& c) {
    State& S = c.S;
    if (!c.p.leftSlopeAtSpeed || c.p.slopeLeaveCount == S.seen.slopeLeaves) {
        return;
    }
    S.seen.slopeLeaves = c.p.slopeLeaveCount;
    if (S.mode == Move::Gait || S.mode == Move::Idle || S.mode == Move::Slide) {
        biped::RollStartInput in;
        in.prevPose = S.lastPose;
        in.prevX = lastXOf(S);
        in.prevY = lastYOf(S);
        in.enterSeconds = 0.18;
        biped::rollStart(c.body, c.tu(), S.roll, in);
        S.mode = Move::Roll;
        S.rollChain = true;
        clearTransients(S);
        clearFeet(S);
        S.ubBlend.reset();
    }
}

// The front aerial (the physics' cue): from any generator on the ground or the wall; and its end.
void handOverCart(Context& c) {
    State& S = c.S;
    const platformer::Body& p = c.p;
    if (aerialCue(c)) {
        biped::CartwheelStartInput in;
        in.prevPose = S.lastPose;
        in.prevX = lastXOf(S);
        in.prevY = lastYOf(S);
        in.dir = p.aerialStarted->direction;
        in.back = p.aerialStarted->backward;
        in.wallSeconds = p.aerialStarted->wallSeconds;
        in.yawDeg = S.yaw;
        biped::cartStart(c.body, c.tu(), S.cart, in);
        S.seen.aerials = p.aerialCount;
        S.mode = Move::Cartwheel;
        clearTransients(S);
        clearFeet(S);
        S.ubBlend.reset();
        S.rollChain = false;
        return;
    }
    // Catching a lip takes over the pose and its clock. Never resume the aerial on top.
    if (S.mode != Move::Cartwheel || (!S.cart.done && !p.ledge)) {
        return;
    }
    // It ends on the kick foot's landing: as a jump's.
    const Feet cf = S.cart.feet.value_or(Feet{});
    const bool moving = c.sp > 15;
    if (!p.onGround) {
        biped::airStart(c.body, c.tu(), S.air,
                        airStartFrom(c, biped::AirKind::Fall, std::min(1.0, c.sp / 125)));
        S.mode = Move::Air;
        if (!p.ledge) {
            S.ubBlend = upperBlend(S, pelvisBone | upperBones | legBones, Move::Air, 0.15);
        }
        return;
    }
    const biped::Landing L =
        biped::landing(c.tu(), S.vyAir, c.PL.gravity, moving ? std::min(1.0, c.sp / 125) : 0);
    S.absorb = LandAbsorb{0, L, biped::landAt(c.tu(), 0, L)};
    c.out.landed = Frame::Landed{L, false};
    if (moving) {
        biped::GaitLanding land;
        land.pose = S.lastPose.value_or(biped::Pose{});
        land.foot = S.cart.kick;
        land.at = 0.5;
        land.swingU = 0.6;
        land.drawn = c.in.overlay.drawn;
        S.carry = carryOf(c, biped::gaitStart(c.body, c.tu(), S.gait, c.gin, cf, land), true);
        S.mode = Move::Gait;
    } else {
        // Standing: the lead foot steps down onto its place, set there at once.
        S.settle = {};
        S.settle[biped::index(S.cart.lead)] = biped::IdleSettle{cf[biped::index(S.cart.lead)], 0, 0.22};
        S.mode = Move::Idle;
        S.anchors = landedFeet(c);
        S.handover = Handover::Up;
    }
    S.ubBlend = upperBlend(S, upperBones, S.mode, 0.18);
}

// Ground <-> air: a jump at once, a fall off a ledge after 0.06 s; a landing, its roll; a roll's end.
void handOverAir(Context& c) {
    State& S = c.S;
    const platformer::Body& p = c.p;
    const double dirF = c.dirF;
    const bool slopeRoll = S.mode == Move::Roll && S.rollChain && !S.roll.done;
    if (S.mode != Move::Air && S.mode != Move::Wall && S.mode != Move::Cartwheel && !p.onGround &&
        (c.p.velocity.y < -60 || (S.offT > 0.06 && !slopeRoll))) {
        std::optional<Side> lead;
        if (S.mode == Move::Gait) {
            const auto& F = S.gait.feet;
            const auto& R = F[0];
            const auto& L = F[1];
            lead = R.stance && !L.stance   ? Side::Left
                   : L.stance && !R.stance ? Side::Right
                   : (R.ankle.value_or(math::Vec3{}).x - L.ankle.value_or(math::Vec3{}).x) *
                               (p.facing < 0 ? -1 : 1) >
                           0
                       ? Side::Right
                       : Side::Left;
        }
        biped::AirStartInput in = airStartFrom(
            c, p.velocity.y < -60 ? biped::AirKind::Jump : biped::AirKind::Fall, std::min(1.0, c.sp / 125));
        in.lead = lead;
        biped::airStart(c.body, c.tu(), S.air, in);
        if (S.mode == Move::Climb || S.mode == Move::Slide) {
            S.ubBlend = upperBlend(S, upperBones | legBones, Move::Air, 0.18);
        }
        S.mode = Move::Air;
        clearTransients(S);
        S.jumps = p.jumpsMade;
        c.out.tookOff = true;
    } else if (S.mode == Move::Air && p.onGround) {
        const biped::Landing L =
            biped::landing(c.tu(), S.vyAir, c.PL.gravity, c.sp > 15 ? std::min(1.0, c.sp / 125) : 0);
        // A big drop while moving forward: a roll; else the legs absorb it.
        if (L.heightM >= c.PL.rollFromDropMetres && c.sp >= c.tu().roll.v * 25 && p.velocity.x * dirF > 0) {
            biped::RollStartInput in;
            in.prevPose = S.lastPose;
            in.prevX = lastXOf(S);
            in.prevY = lastYOf(S);
            biped::rollStart(c.body, c.tu(), S.roll, in);
            S.mode = Move::Roll;
            S.absorb.reset();
            S.carry.reset();
            c.out.landed = Frame::Landed{L, true};
        } else {
            const Feet feet = landedFeet(c);
            S.absorb = LandAbsorb{0, L, biped::landAt(c.tu(), 0, L)};
            if (c.sp > 15) {
                biped::GaitLanding land;
                land.pose = S.lastPose.value_or(biped::Pose{});
                land.drawn = c.in.overlay.drawn;
                S.carry = carryOf(c, biped::gaitStart(c.body, c.tu(), S.gait, c.gin, feet, land), true);
                S.mode = Move::Gait;
            } else {
                S.mode = Move::Idle;
                S.anchors = feet;
                S.settle = {};
                S.handover = Handover::Yes;
            }
            S.ubBlend = upperBlend(S, upperBones, S.mode, 0.18);
            c.out.landed = Frame::Landed{L, false};
        }
    } else if (S.mode == Move::Roll && S.roll.done && S.rollChain && p.onGround && p.slide &&
               p.slide->speedAlong >= c.PL.slideRollSpeed) {
        // Rolling on down the slope: the next roll from this one's end.
        biped::RollStartInput in;
        in.prevPose = S.lastPose;
        in.prevX = lastXOf(S);
        in.prevY = lastYOf(S);
        in.enterSeconds = 0.12;
        biped::rollStart(c.body, c.tu(), S.roll, in);
    } else if (S.mode == Move::Roll && S.roll.done && p.onGround && p.slide) {
        biped::SlideStartInput in;
        in.prevPose = S.lastPose;
        in.prevX = lastXOf(S);
        in.prevY = lastYOf(S);
        in.cheat = c.in.overlay.cheat;
        biped::slideStart(c.body, c.tu(), S.slide, in);
        S.mode = Move::Slide;
        S.rollChain = false;
        S.ubBlend.reset();
        clearFeet(S);
        S.handover = Handover::None;
    } else if (S.mode == Move::Roll && S.roll.done) {
        const double quick = S.rollChain ? 0 : c.in.overlay.rollSeconds / 2;
        S.rollChain = false;
        // Out of the roll's crouch: its depth against the next generator's pelvis rises like a landing's
        // recovery, with its trunk lean; what is left goes as a hand-over.
        const Feet rf = S.roll.feet.value_or(Feet{});
        const biped::Pose last = S.lastPose.value_or(biped::Pose{});
        const bool moving = c.sp > 15;
        math::Vec3 nr;
        if (moving) {
            biped::GaitInput gi = c.gin;
            gi.brake.reset();
            biped::GaitLanding land;
            land.pose = last;
            land.at = 0.5;
            nr = biped::gaitStart(c.body, c.tu(), S.gait, gi, rf, land).root;
        } else {
            biped::Pose base;
            base.joints = c.stand;
            base.yawDeg = S.yaw;
            nr = biped::grounded(c.body, base, c.x, c.y, c.opts).root;
        }
        const biped::Landing exitL =
            exitLanding(std::max(0.0, ((last.root.y - S.lastY) - (nr.y - c.y)) / c.unit),
                        -((last.root.x - S.lastX) - (nr.x - c.x)) * dirF / c.unit,
                        c.tu().roll.keys.back().lean, quick > 0 ? quick : 0.35);
        S.absorb = LandAbsorb{0, exitL, biped::landAt(c.tu(), 0, exitL)};
        c.brake = sumBrake(S);
        c.gin.brake = c.brake;
        S.ubBlend = upperBlend(S, upperBones, moving ? Move::Gait : Move::Idle, 0.15);
        if (moving) {
            biped::GaitLanding land;
            land.pose = last;
            land.at = 0.5;
            S.carry = carryOf(c, biped::gaitStart(c.body, c.tu(), S.gait, c.gin, rf, land), false);
            S.mode = Move::Gait;
            // The leg the gait starts swinging is in the air, so it can blend without sliding.
            for (const Side s : biped::sides) {
                if (!S.gait.feet[biped::index(s)].stance) {
                    S.ubBlend->ids |= legBonesOf(s);
                }
            }
        } else {
            const Feet tf = tplFeet(c);
            Feet an{};
            for (const Side s : biped::sides) {
                const std::size_t i = biped::index(s);
                const auto g = ground(c, rf[i].x);
                const auto gt = ground(c, tf[i].x);
                an[i] = {rf[i].x, (g ? *g : c.y) + tf[i].y - (gt ? *gt : c.y), rf[i].z};
            }
            S.mode = Move::Idle;
            S.anchors = an;
            S.settle = {};
            S.handover = Handover::Yes;
        }
    } else if (S.mode == Move::Air) {
        // A double jump (a salto); a jump in the coyote time after walking off a ledge.
        if (p.jumpsMade == 2 && S.jumps != 2) {
            biped::airDouble(S.air, true);
        } else if (S.air.kind == biped::AirKind::Fall && p.velocity.y < -60) {
            biped::airDouble(S.air, false);
        }
        S.jumps = p.jumpsMade;
    }
}

// The climb: on steep ground, from any generator on the ground once the slope is at her feet; off it at
// its top or pressing down it, into the gait (from the climb's feet) or the idle.
void handOverClimb(Context& c) {
    State& S = c.S;
    const platformer::Body& p = c.p;
    if (c.climbs && p.onGround && S.mode != Move::Climb && S.mode != Move::Roll && S.mode != Move::Air &&
        S.mode != Move::Wall && S.mode != Move::Cartwheel) {
        biped::SlopeStartInput in;
        if (S.lastPose) {
            in.previous = biped::SlopeBefore{*S.lastPose, S.lastX, S.lastY};
        }
        in.beforeThat = S.prev2;
        in.gait = S.mode == Move::Gait ? &S.gait : nullptr;
        in.speedMs = std::abs(p.velocity.x) / 25;
        in.cheat = c.in.overlay.cheat;
        biped::slopeStart(c.body, c.tu(), S.climb, in);
        // The limbs' rhythm goes on from the gait's phase: the physics' clock takes it over, at its rate
        // from this frame, between the steps as the clock is read.
        const double ph = S.climb.phase;
        const double fr = p.climbBaseSpeed
                              ? platformer::climbCycle(
                                    p, c.in.model, [&](double v) { return walkCycleOf(c, v); }, ph)
                                    .value_or(platformer::ClimbCycle{})
                                    .frequencyHz
                              : 0;
        const double a = c.in.blend.alpha;
        c.out.climbBegins = Frame::ClimbPhase{.now = ph + fr * (1 - a) * platformer::fixedStepSeconds,
                                              .previous = ph - fr * a * platformer::fixedStepSeconds};
        S.climbPhaseNow = ph;
        S.ubBlend.reset();
        S.mode = Move::Climb;
        clearTransients(S);
        clearFeet(S);
        return;
    }
    if (!(S.mode == Move::Climb && p.onGround && !c.climbs)) {
        return;
    }
    const Feet cf = S.climb.feet;
    const bool moving = c.sp > 15 || c.in.move != 0;
    c.fromClimb = moving;
    S.ubBlend = upperBlend(S, upperBones, moving ? Move::Gait : Move::Idle, 0.2);
    const double dirF = c.dirF;
    if (moving) {
        const auto& cs = S.climb.feetState;
        std::vector<Side> pl;
        for (const Side s : biped::sides) {
            const auto& f = cs[biped::index(s)];
            if (S.climb.feetPlaced && (f.stance || f.u >= 0.999)) {
                pl.push_back(s);
            }
        }
        std::optional<Side> planted;
        if (pl.size() == 2) {
            planted = (cf[0].x - cf[1].x) * dirF > 0 ? Side::Right : Side::Left;
        } else if (pl.size() == 1) {
            planted = pl[0];
        }
        const double duty = S.climb.params.duty != 0 ? S.climb.params.duty : 0.5;
        const double phi = S.climb.phase;
        std::array<std::optional<double>, 2> sw{};
        bool byPhase = true; // (a run has both feet in the air by turns)
        for (const Side s : biped::sides) {
            const auto& f = cs[biped::index(s)];
            if (S.climb.feetPlaced && !f.stance) {
                sw[biped::index(s)] = std::min(0.99, f.drawnU ? *f.drawnU : f.u);
                byPhase = byPhase && std::fmod(phi + (s == Side::Right ? 0.0 : 0.5), 1.0) >= duty - 0.05;
            }
        }
        const biped::Pose last = S.lastPose.value_or(biped::Pose{});
        biped::GaitLanding land;
        land.pose = last;
        Feet start = cf;
        if (byPhase) {
            land.phase = phi;
            land.swing = sw;
        } else if (planted) {
            land.planted = planted;
            const auto& o = cs[biped::index(biped::other(*planted))];
            land.swingU = S.climb.feetPlaced && !o.stance ? o.u : 0;
        } else {
            start = tplFeet(c);
        }
        // The last climbing shoe often has its heel up. Anchor the flat footprint
        // under its toe, instead of treating the rolled ankle as a flat one.
        if (S.lastPose && (byPhase || planted)) {
            const auto solved = biped::solve(c.body, *S.lastPose, c.opts);
            for (const Side s : biped::sides) {
                if (cs[biped::index(s)].stance) {
                    const auto tip = solved.points[biped::sided(biped::TipR, s)];
                    start[biped::index(s)].x = tip.x - dirF * c.tu().tipF.x * c.unit;
                }
            }
        }
        const biped::Pose g0 = biped::gaitStart(c.body, c.tu(), S.gait, c.gin, start, land);
        S.carry = carryOf(c, g0, true);
        S.mode = Move::Gait;
        // gaitStart already takes the hips, the support footprint and the free leg's
        // angles from the climb. Blending the legs a second time drags the shoe along
        // with the box on the first step over the edge.
        S.ubBlend->T = c.in.walk ? 0.20 : 0.13;
    } else {
        const Feet tf = tplFeet(c);
        for (const Side s : biped::sides) {
            S.settle[biped::index(s)] =
                biped::IdleSettle{cf[biped::index(s)], -static_cast<double>(biped::index(s)) * 0.08, 0.22};
        }
        S.mode = Move::Idle;
        S.anchors = tf;
        S.handover = Handover::Yes;
    }
}

// The slide down steep ground: from the gait or the idle, on her heels; off it where the slope ends.
void handOverSlide(Context& c) {
    State& S = c.S;
    const platformer::Body& p = c.p;
    if (p.slide && p.onGround && (S.mode == Move::Gait || S.mode == Move::Idle)) {
        biped::SlideStartInput in;
        in.prevPose = S.lastPose;
        in.prevX = lastXOf(S);
        in.prevY = lastYOf(S);
        in.cheat = c.in.overlay.cheat;
        biped::slideStart(c.body, c.tu(), S.slide, in);
        S.mode = Move::Slide;
        S.ubBlend.reset();
        if (c.fromClimb) {
            // Turning downhill reverses the knee pole. Carry the local joint angles
            // through the turn while the slide takes over the shoe targets.
            S.ubBlend = upperBlend(S, legBones, Move::Slide, 0.14);
        }
        clearFeet(S);
        clearTransients(S);
    } else if (S.mode == Move::Slide && p.onGround && !p.slide && S.slide.feet) {
        const Feet sf = *S.slide.feet;
        const bool moving = c.sp > 15;
        S.ubBlend = upperBlend(S, upperBones, moving ? Move::Gait : Move::Idle, 0.2);
        if (moving) {
            biped::GaitLanding land;
            land.pose = S.lastPose.value_or(biped::Pose{});
            S.carry = carryOf(c, biped::gaitStart(c.body, c.tu(), S.gait, c.gin, tplFeet(c), land), true);
            S.mode = Move::Gait;
            S.ubBlend->ids = upperBones | legBones;
        } else {
            const Feet tf = tplFeet(c);
            for (const Side s : biped::sides) {
                S.settle[biped::index(s)] = biped::IdleSettle{
                    sf[biped::index(s)], -static_cast<double>(biped::index(s)) * 0.08, 0.22};
            }
            S.mode = Move::Idle;
            S.anchors = tf;
            S.handover = Handover::Yes;
        }
    }
}

// Idle <-> gait (0.6 m/s to start, below 0.3 m/s on the ground to stop); stopping: settling steps.
void handOverIdleGait(Context& c) {
    State& S = c.S;
    const platformer::Body& p = c.p;
    if (S.mode == Move::Idle && p.onGround && c.sp > 15) {
        const Feet feet0 = S.lastFeet ? *S.lastFeet : tplFeet(c);
        std::optional<biped::GaitLanding> land;
        if (S.lastPose) {
            biped::GaitLanding l;
            l.pose = *S.lastPose;
            l.stand = true;
            land = l;
        }
        biped::gaitStart(c.body, c.tu(), S.gait, c.gin, feet0, land);
        S.mode = Move::Gait;
        clearFeet(S);
        // A hand-over blend into the idle still going goes on into the gait.
        if (S.ubBlend && S.ubBlend->mode == Move::Idle) {
            S.ubBlend->mode = Move::Gait;
        } else if (S.crouchK > 0.01 && S.lastPose) {
            // Crouched: the idle goes on beside the walk for T s, on its feet, as deep as the crouch is now,
            // and the pose fades from its into the walk's.
            UpperBlend b = upperBlend(S, pelvisBone | upperBones | legBones, Move::Gait, 0.25);
            b.feet = true;
            b.live = Live{S.idle, feet0};
            S.ubBlend = b;
        }
    } else if (S.mode == Move::Gait && p.onGround && c.sp < 7.5 && !c.fromClimb) {
        // The feet from where they are drawn: the gait's legs may still be blending from the last
        // generator's.
        const Feet tf = tplFeet(c);
        Feet an{};
        const double dur = 0.28;
        struct Step {
            Side s;
            bool air;
            double off;
            math::Vec3 a;
        };
        std::vector<Step> steps;
        std::optional<biped::Solved> ra;
        if (S.lastPose) {
            ra = biped::solve(c.body, *S.lastPose, c.opts);
        }
        for (const Side s : biped::sides) {
            const std::size_t i = biped::index(s);
            const auto& f = S.gait.feet[i];
            const math::Vec3 a =
                ra ? ra->bones[biped::sided(biped::ShankR, s)].end : f.ankle.value_or(math::Vec3{});
            const double off = std::abs(a.x - tf[i].x);
            if (!f.stance || off > 5) {
                steps.push_back({s, !f.stance, off, a});
            } else {
                an[i] = a;
            }
        }
        std::stable_sort(steps.begin(), steps.end(),
                         [](const Step& a, const Step& b) { return a.air != b.air ? a.air : a.off > b.off; });
        S.settle = {};
        for (std::size_t i = 0; i < steps.size(); ++i) {
            const std::size_t k = biped::index(steps[i].s);
            an[k] = tf[k];
            S.settle[k] = biped::IdleSettle{steps[i].a, -static_cast<double>(i) * 0.6 * dur, dur};
        }
        S.mode = Move::Idle;
        S.anchors = an;
        S.handover = Handover::Yes;
        S.ubBlend = upperBlend(S, upperBones, Move::Idle, 0.15);
        // Crouched: the legs too, and the hand-over's pelvis on the same curve.
        if (S.crouchK > 0.01) {
            S.ubBlend->ids |= pelvisBone | legBones;
            S.ubBlend->T = 0.2;
            S.ubBlend->feet = true;
            S.handoverT = 0.2;
        }
    }
}

bool offTheGround(Move mode) {
    return mode == Move::Air || mode == Move::Wall || mode == Move::Cartwheel;
}

// For a caller that goes over from pose to pose itself, and draws another one in the air than this: what
// comes after the air or a wall takes nothing over from the pose before it, neither what is left of its turn
// nor its trunk nor where it had the pelvis. On a wall she has her back to it at any moment: feet that keep
// their places on it while she turns round would cross.
void beginAfresh(Context& c, Move before) {
    State& S = c.S;
    if (c.in.overlay.drawn == nullptr) {
        return;
    }
    if (S.mode == Move::Wall) {
        S.yaw = c.gin.yawDeg = S.yawTarget;
        S.yawV = 0;
    }
    if (S.mode != before && (offTheGround(before) || offTheGround(S.mode))) {
        S.ubBlend.reset();
        S.spinC.reset();
        S.carry.reset();
        S.handover = Handover::None;
        S.handoverT.reset();
        S.wall.entry.reset();
        S.style.position = {};
        S.prevMode = S.mode;
    }
}

} // namespace

void handOvers(Context& c) {
    const Move before = c.S.mode;
    handOverWall(c);
    handOverSlopeOff(c);
    handOverCart(c);
    handOverAir(c);
    handOverClimb(c);
    handOverSlide(c);
    handOverIdleGait(c);
    beginAfresh(c, before);
}

} // namespace prkos::animator::detail
