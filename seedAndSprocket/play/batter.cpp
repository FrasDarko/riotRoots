#include "play/batter.hpp"

#include <algorithm>

namespace seedAndSprocket::play {
namespace {
using prkos::math::Vec2;

const std::array<Slider<SwingSettings>, 2> swingSliderTable = {{
    slider(&SwingSettings::chargeSeconds, "chargeSeconds", "Full charge after", 0.06, 1.5, 0.02, 1, "s"),
    slider(&SwingSettings::speed, "speed", "Strike tempo", 0.5, 2, 0.05, 1, "×"),
}};

prkos::platformer::Level levelOf(const Arena& arena) {
    return {arena.solid, {0, 0, arena.width, arena.height}};
}
} // namespace

std::span<const Slider<SwingSettings>> swingSettingsSliders() {
    return swingSliderTable;
}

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
    : spawn(at), rig_(&rig), tuning_(&tuning),
      animator_(std::make_unique<prkos::animator::BipedAnimator>(
          rig, prkos::animator::Tunings{tuning.motion, tuning.swing, tuning.style, tuning.look})) {
    place(arena, at);
}

void Batter::place(const Arena& arena, Vec2 at) {
    // (the prototype's place and settleP: in the level, at rest, drawn where it is)
    depth = {};
    crossing.reset();
    playPose_.reset();
    runSwing_.reset();
    leapNext_ = false;
    prkos::platformer::place(body, tuning_->model.params, levelOf(arena), at);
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
    pendingJump = pendingAerial = false;
}

prkos::platformer::Intent Batter::intentFor(const CharacterButtons& b) {
    prkos::platformer::Intent in;
    in.move = (b.right ? 1 : 0) - (b.left ? 1 : 0);
    in.walk = b.walk;
    in.jumpHeld = b.jumpHeld;
    // (down crouches - the swing's key takes it to aim)
    in.crouch = b.down && !b.swing;
    pendingJump = pendingJump || b.jumpPressed;
    pendingAerial = pendingAerial || b.aerialPressed;
    in.jumpPressed = pendingJump;
    in.aerialPressed = pendingAerial;
    return in;
}

prkos::biped::SwingInput Batter::swingInput(const CharacterButtons& b, const TimingTuning& timing) const {
    const SwingSettings& S = tuning_->swingSettings;
    prkos::biped::SwingInput in;
    in.held = b.swing;
    in.aim = keyAim(tuning_->swing, b.up, b.down, b.left || b.right, body.onGround);
    in.mode = S.mode;
    in.chargeSeconds = S.chargeSeconds;
    in.speed = S.speed;
    in.waitSeconds = std::max(timing.waitSeconds, timing.waitMaxSeconds);
    const int move = int(b.right) - int(b.left);
    if (!crossing && body.onGround && !b.walk && move * body.velocity.x > tuning_->model.params.walkSpeed) {
        in.setupSeconds = RunSwing::seconds;
    }
    return in;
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
    } else if (runSwing_ && runSwing_->leap && !runSwing_->launched) {
        // Push off once, after the first crossover step. The ordinary collision
        // solver handles a low ceiling and the landing.
        const auto& swing = animator().swingState();
        if (swing.t >= swing.strike.D - RunSwing::seconds + .05) {
            runSwing_->launched = true;
            if (body.onGround && !pendingJump) {
                once.hopHeight = .44 * unitsPerMetre;
            }
        }
    }
    prkos::platformer::step(body, dt, once, level, tuning_->model, walkCycle);
    if (body.onGround) {
        crossing.reset();
    }
    pendingJump = pendingAerial = false; // an edge counts once
    // (fell out of the level: back at its spawn)
    if (body.position.y > arena.height + 60) {
        place(arena, spawn);
    }
}

} // namespace seedAndSprocket::play
