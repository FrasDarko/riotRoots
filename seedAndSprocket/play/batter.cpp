#include "play/batter.hpp"

#include "prkos/motion/animator/levelProbes.hpp"

#include <cmath>

namespace seedAndSprocket::play {
namespace {
using prkos::math::Vec2;

prkos::platformer::Level levelOf(const Arena& arena) {
    return {arena.solid, {0, 0, arena.width, arena.height}};
}
prkos::animator::Tunings tuningsOf(const BatterTuning& tuning) {
    return {tuning.motion, tuning.swing, tuning.style, tuning.look};
}
/// @param aim The clock's: +1 up, -1 down.
prkos::layers::Aim arcAimed(int aim) {
    using prkos::layers::Aim;
    return aim > 0 ? Aim::Up : aim < 0 ? Aim::Down : Aim::Flat;
}
} // namespace

prkos::biped::SwingTuning battingSwing() {
    prkos::biped::SwingTuning swing;
    // Reach through the pitch with the hips already turned. The barrel
    // elevation levels it against the downward angle of the forward aim.
    swing.keys.H.con1 = {23, 55, -10, 0, 15, 20, 32, 8, 6, 0, 2, -38, -22};
    swing.keys.H.con2 = {9, 62, -5, 0, 16, 36, 29, 7, 15, 1, 2, -38, -22};
    swing.keys.H.fin2 = {106, 28, 12, 90, 56, 74, 108, -7, 14, 4, -6, -34, -20};
    swing.extensionGrip = -44;
    return swing;
}

Batter::Batter(const prkos::biped::Body& rig, const BatterTuning& tuning, const Arena& arena, Vec2 at)
    : spawn(at), composer_(rig, tuning.animation), rig_(&rig), tuning_(&tuning),
      animator_(std::make_unique<prkos::animator::BipedAnimator>(rig, tuningsOf(tuning))) {
    place(arena, at);
}

void Batter::place(const Arena& arena, Vec2 at) {
    // (the prototype's place and settleP: in the level, at rest, drawn where it is)
    depth = {};
    crossing.reset();
    playPose_.reset();
    layered_ = nullptr;
    composer_.reset();
    clock.reset();
    clockEvents = {};
    passing.clear();
    // `platformer::place` keeps what a tool that moves a body wants kept, an aerial under way too: she would
    // hold its direction, without a say in it, down to the ground. She starts anew instead.
    prkos::platformer::Body anew;
    anew.facing = body.facing;
    anew.wallJumpCount = body.wallJumpCount; // (the animation goes by the counts' changes)
    anew.aerialCount = body.aerialCount;
    anew.slopeLeaveCount = body.slopeLeaveCount;
    body = anew;
    prkos::platformer::place(body, tuning_->model.params, levelOf(arena), at);
    drivers_.reset(body);
    blend.keep(body);
    drawnPosition = body.position;
    drawnVelocity = body.velocity;
}

void Batter::respawn(const Arena& arena, Vec2 at) {
    place(arena, at);
    // (the prototype: the animation back to idle - here all of it anew)
    animator_ = std::make_unique<prkos::animator::BipedAnimator>(*rig_, tuningsOf(*tuning_));
    base_.reset();
    frame = nullptr;
    lastBarrel.reset();
    pendingJump = pendingAerial = pendingSwing = false;
}

prkos::platformer::Intent Batter::intentFor(const CharacterButtons& b) {
    prkos::platformer::Intent in;
    in.move = (b.right ? 1 : 0) - (b.left ? 1 : 0);
    in.walk = b.walk;
    in.jumpHeld = b.jumpHeld;
    pendingSwing = pendingSwing || b.swingPressed;
    pendingJump = pendingJump || b.jumpPressed;
    pendingAerial = pendingAerial || b.aerialPressed;
    in.jumpPressed = pendingJump;
    in.aerialPressed = pendingAerial;
    in.grabLedge = !b.down && !crossing && !clock.striking() && !pendingSwing;
    return in;
}

prkos::biped::SwingInput Batter::swingInput(double share) const {
    constexpr double step = prkos::platformer::fixedStepSeconds;
    const SwingSettings& settings = tuning_->swingSettings;
    const auto& aims = tuning_->swing.aim;
    const int aim = clock.aim();
    prkos::biped::SwingInput in;
    in.aim = aim > 0 ? aims.fwdUp : aim < 0 ? aims.fwdDown : aims.fwd;
    // (as late as the body is drawn)
    in.cue = prkos::biped::SwingCue{.number = clock.number(),
                                    .striking = clock.striking(),
                                    .seconds = clock.sincePress() - (1 - share) * step,
                                    .loadSeconds = StrikeClock::readyAt(settings, step),
                                    .contactSeconds = StrikeClock::contactAt(settings, step),
                                    .endSeconds = StrikeClock::endAt(settings, step)};
    return in;
}

void Batter::advanceLayers(const Arena& arena, const prkos::animator::Input& input) {
    if (!tuning_->layered) {
        if (base_) {
            base_.reset();
            composer_.reset();
            layered_ = nullptr;
        }
        return;
    }
    if (!base_) {
        base_ = std::make_unique<BasePose>(*rig_, tuningsOf(*tuning_), animator_->seenCues());
        drivers_.reset(body);
    }
    base_->update(input, layered_, tuning_->animation.spin.rollSeconds);
    followAnimator();
    const double alpha = input.blend.alpha;
    const prkos::animator::Frame& base = baseFrame();
    layeredPass_ = poseForPass(base.pose, base.solved, {.cheat = input.overlay.cheat}, base.move, alpha);
    constexpr double reachUnits = 24;
    // (the line a slope's staircase of cells stands for, which the generators climb on too)
    const prkos::animator::SmoothProbe line{arena.solid, arena.solidCellsPerUnit, reachUnits, reachUnits};
    prkos::layers::DrawnMoment now{.frame = base,
                                   .body = body,
                                   .model = tuning_->model,
                                   .generated = layeredPass_ ? *layeredPass_ : base.solved,
                                   .box = input.blend.drawn(body),
                                   .share = alpha,
                                   .seconds = input.dtSeconds,
                                   .over = crossing.has_value(),
                                   .stepsAside = layeredPass_.has_value()};
    now.ground = prkos::biped::GroundQuery(line);
    if (clock.striking()) {
        constexpr double step = prkos::platformer::fixedStepSeconds;
        const double contact = StrikeClock::contactAt(tuning_->swingSettings, step);
        now.strike = {.number = clock.number(),
                      .seconds = clock.sincePress() - (1 - alpha) * step - contact,
                      .aim = drawnAim_,
                      .side = clock.side()};
    }
    layered_ = &composer_.compose(drivers_.at(tuning_->animation, now));
}

void Batter::fixedStep(const prkos::platformer::Intent& in, const prkos::platformer::Level& level,
                       const Arena& arena, double dt) {
    blend.keep(body);
    const prkos::animator::BipedAnimator* anim = animator_.get();
    const auto walkCycle = [anim](double mps) { return anim->walkCycle(mps); };
    prkos::platformer::Intent once = in;
    once.jumpPressed = pendingJump;
    once.aerialPressed = pendingAerial;
    if (crossing) {
        once.hopHeight = PassingDepth::hopMetres * unitsPerMetre;
        once.jumpHeld = true;
        once.move = 0;
    }
    once.holdFacing = clock.striking();
    once.grabLedge = in.grabLedge && !once.holdFacing && !crossing && !pendingSwing;
    const prkos::platformer::Body before = body;
    prkos::platformer::step(body, dt, once, level, tuning_->model, walkCycle);
    if (body.onGround) {
        crossing.reset();
    }
    const bool hadArrived = clock.arrived();
    clockEvents = clock.step(tuning_->swingSettings,
                             {.pressed = pendingSwing,
                              .up = buttons.up,
                              .down = buttons.down,
                              .facing = body.facingAfter.value_or(body.facing),
                              .wallJumped = body.wallJumpCount != before.wallJumpCount},
                             dt);
    if (!hadArrived ||
        !clock.arrived()) { // (up and down are read at the contact, and drawn as they were there)
        drawnAim_ = arcAimed(clock.aim());
    }
    if (clockEvents.started || clockEvents.ended) { // (she turns when a swing ends)
        body.facing = body.facingAfter.value_or(body.facing);
        body.facingAfter.reset();
    }
    if (tuning_->layered) {
        drivers_.step(tuning_->animation, {.before = before,
                                           .body = body,
                                           .intent = once,
                                           .level = level,
                                           .model = tuning_->model,
                                           .walkCycle = walkCycle,
                                           .frame = base_ ? base_->frame() : nullptr,
                                           .over = crossing.has_value(),
                                           .strikes = clock.striking(),
                                           .seconds = dt});
    }
    pendingJump = pendingAerial = pendingSwing = false; // an edge counts once
    // (fell out of the level: back at its spawn)
    if (body.position.y > arena.height + 60) {
        place(arena, spawn);
    }
}

} // namespace seedAndSprocket::play
