#include "play/batter.hpp"

#include "prkos/motion/animator/levelProbes.hpp"

#include <cmath>

namespace seedAndSprocket::play {
namespace {
using prkos::math::Vec2;

prkos::platformer::Level levelOf(const Arena& arena) {
    return {arena.solid, {0, 0, arena.width, arena.height}};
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
      animator_(std::make_unique<prkos::animator::BipedAnimator>(
          rig, prkos::animator::Tunings{tuning.motion, tuning.swing, tuning.style, tuning.look})) {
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
    prkos::platformer::place(body, tuning_->model.params, levelOf(arena), at);
    drivers_.reset(body);
    blend.previousPosition = body.position;
    blend.previousVelocity = body.velocity;
    blend.previousClimbPhase = body.climbPhase;
    drawnPosition = body.position;
    drawnVelocity = body.velocity;
}

void Batter::respawn(const Arena& arena, Vec2 at) {
    place(arena, at);
    // (the prototype: the animation back to idle - here all of it anew)
    animator_ = std::make_unique<prkos::animator::BipedAnimator>(
        *rig_, prkos::animator::Tunings{tuning_->motion, tuning_->swing, tuning_->style, tuning_->look});
    frame = nullptr;
    lastBarrel.reset();
    pendingJump = pendingAerial = pendingSwing = false;
}

prkos::platformer::Intent Batter::intentFor(const CharacterButtons& b) {
    prkos::platformer::Intent in;
    in.move = (b.right ? 1 : 0) - (b.left ? 1 : 0);
    in.walk = b.walk;
    in.jumpHeld = b.jumpHeld;
    // (down crouches; with a swing it aims, and she neither goes down for it nor gets up)
    in.crouch = b.down && (body.crouching || !(b.swing || clock.striking()));
    pendingSwing = pendingSwing || b.swingPressed;
    pendingJump = pendingJump || b.jumpPressed;
    pendingAerial = pendingAerial || b.aerialPressed;
    in.jumpPressed = pendingJump;
    in.aerialPressed = pendingAerial;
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
                                    .ready = clock.phase() == StrikeClock::Phase::Ready,
                                    .seconds = clock.sincePress() - (1 - share) * step,
                                    .contactSeconds = StrikeClock::contactAt(settings, step),
                                    .endSeconds = StrikeClock::endAt(settings, step)};
    return in;
}

void Batter::composeLayers(const Arena& arena, const prkos::biped::SolveOptions& options) {
    if (!tuning_->layered) {
        composer_.reset();
        layered_ = nullptr;
        return;
    }
    if (layered_ == nullptr) { // (turned on just now)
        drivers_.reset(body);
    }
    layeredPass_ = poseForPass(frame->unswung, frame->unswungSolved, options);
    constexpr double reachUnits = 24;
    const prkos::animator::SurfaceProbe under{arena.solid, reachUnits, reachUnits};
    prkos::layers::DrawnMoment now{.frame = *frame,
                                   .body = body,
                                   .model = tuning_->model,
                                   .generated = layeredPass_ ? *layeredPass_ : frame->unswungSolved,
                                   .box = drawnPosition,
                                   .share = blend.alpha,
                                   .seconds = frameSeconds,
                                   .over = crossing.has_value()};
    now.ground = prkos::biped::GroundQuery(under);
    if (clock.phase() != StrikeClock::Phase::Off) {
        constexpr double step = prkos::platformer::fixedStepSeconds;
        const double contact = StrikeClock::contactAt(tuning_->swingSettings, step);
        now.strike = {.number = clock.number(),
                      .ready = clock.phase() == StrikeClock::Phase::Ready,
                      .seconds = clock.sincePress() - (1 - blend.alpha) * step - contact,
                      .aim = drawnAim_,
                      .side = clock.side()};
    }
    layered_ = &composer_.compose(drivers_.at(tuning_->animation, now));
}

void Batter::fixedStep(const prkos::platformer::Intent& in, const prkos::platformer::Level& level,
                       const Arena& arena, double dt) {
    blend.previousPosition = body.position;
    blend.previousVelocity = body.velocity;
    blend.previousClimbPhase = body.climbPhase;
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
    const prkos::platformer::Body before = body;
    prkos::platformer::step(body, dt, once, level, tuning_->model, walkCycle);
    if (body.onGround) {
        crossing.reset();
    }
    const bool hadArrived = clock.arrived();
    clockEvents = clock.step(tuning_->swingSettings,
                             {.pressed = pendingSwing,
                              .held = buttons.swing,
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
                                           .frame = frame,
                                           .over = crossing.has_value(),
                                           .seconds = dt});
    }
    pendingJump = pendingAerial = pendingSwing = false; // an edge counts once
    // (fell out of the level: back at its spawn)
    if (body.position.y > arena.height + 60) {
        place(arena, spawn);
    }
}

} // namespace seedAndSprocket::play
