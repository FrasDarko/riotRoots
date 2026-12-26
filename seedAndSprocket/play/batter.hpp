/// @file
/// @brief A batter: the game's biped with a bat, on a platformer body, animated, swinging at seeds.
/// @details One batter is a `prkos::platformer::Body` stepped at the session's fixed step, a
/// `prkos::animator::BipedAnimator` that poses it every drawn frame, and the game's rules between them:
/// what its buttons ask of the body (`intentFor`) and of the swing, which runs on a clock of fixed steps of
/// its own (strikeClock.hpp) and never changes how she moves; the animation follows that clock
/// (`swingInput`), aimed at the seed it meets (battingHelp.hpp). What a swing hits is in strikes.hpp. The
/// session owns the batters and runs them in the prototype's order.
///
/// Units: game units (4 cm, y down), seconds, degrees.
///
/// @code
///   BatterTuning tuning;                                  // shared by every batter of a session
///   prkos::biped::Body rig(prkos::biped::defaultBodySpec());
///   Batter her(rig, tuning, arena, arena.spawns.batters[0]);
///   prkos::platformer::Intent intent = her.intentFor(buttons);   // each frame, from its source's buttons
/// @endcode
#pragma once
#include "play/barrelSweep.hpp"
#include "play/basePose.hpp"
#include "play/battingHelp.hpp"
#include "play/controls.hpp"
#include "play/course.hpp"
#include "play/passing.hpp"
#include "play/strikeClock.hpp"
#include "prkos/motion/animator/bipedAnimator.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/look.hpp"
#include "prkos/motion/biped/style.hpp"
#include "prkos/motion/biped/swingTuning.hpp"
#include "prkos/motion/biped/tuning.hpp"
#include "prkos/motion/layers/composer.hpp"
#include "prkos/motion/layers/drivers.hpp"
#include "prkos/motion/platformer/model.hpp"
#include "prkos/motion/platformer/step.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace seedAndSprocket::play {

/// @return The game's contact poses, shared by the animation, prediction and hit tests.
prkos::biped::SwingTuning battingSwing();

/// @brief The tunings every batter of a session shares; the animators borrow them, so they must outlive
/// the session. A tool changes them live.
struct BatterTuning {
    prkos::platformer::Model model; ///< The body's physics.
    prkos::biped::Tuning motion;    ///< The generators.
    prkos::biped::SwingTuning swing = battingSwing();
    prkos::biped::StyleTuning style;
    prkos::biped::LookTuning look;
    SwingSettings swingSettings;
    double styleLevel = 0.5; ///< The style layer's level, 0..1.
    /// She is drawn by the layered animation, not as the generators alone pose her. It changes nothing of how
    /// she moves and strikes, and may be switched at any moment.
    bool layered = true;
    prkos::layers::Animation animation; ///< What the layers go by.
    /// Units: she watches the nearest seed in the air within this (the prototype: 1.5 x the Crawler's
    /// farthest throw, 30 m).
    double lookRangeUnits = 750;
    prkos::math::ObliqueProjection projection{0, 0.4, 0}; ///< How the scene is drawn.
};

/// @brief Where a strike's barrel was tested in a frame (`ballsHit`'s `batPrev`).
struct PlannedBarrel {
    int strike = 0; ///< The strike it belongs to.
    BarrelMoment barrel{};
};

/// @brief One batter.
class Batter {
public:
    /// @param rig,tuning Borrowed: must outlive the batter.
    Batter(const prkos::biped::Body& rig, const BatterTuning& tuning, const Arena& arena,
           prkos::math::Vec2 spawn);

    /// @brief Back at a place, at rest and animated anew (the prototype's R: spawn, the animation to idle).
    void respawn(const Arena& arena, prkos::math::Vec2 at);
    /// @brief Put at a place as the prototype's `place` + `settleP`: the physics only.
    void place(const Arena& arena, prkos::math::Vec2 at);

    /// @return What its buttons ask of the body this frame (the edges of a frame without a fixed step are
    /// kept for the next one).
    prkos::platformer::Intent intentFor(const CharacterButtons& buttons);
    /// @return The animation's swing as the clock has it, at the drawn moment `share` (0..1) between the
    /// last two fixed steps. The meet may turn its aim.
    prkos::biped::SwingInput swingInput(double share) const;

    /// @brief One fixed step of the body (`intent`'s edges once) and of the swing, and the respawn of a body
    /// that fell out.
    void fixedStep(const prkos::platformer::Intent& intent, const prkos::platformer::Level& level,
                   const Arena& arena, double stepSeconds);

    // ---- state (read by the session, a drawer and tests)
    const prkos::biped::Body& rig() const {
        return *rig_;
    }
    prkos::platformer::Body body{};
    prkos::animator::StepBlend blend{};
    prkos::animator::BipedAnimator& animator() {
        return *animator_;
    }
    const prkos::animator::BipedAnimator& animator() const {
        return *animator_;
    }
    /// The last frame's pose and events; null before the first frame.
    const prkos::animator::Frame* frame = nullptr;
    PassingDepth depth; ///< Visual separation from the other character.
    /// Apply the steps under a carried bat and passing footfalls after locomotion.
    void poseForPlay(const prkos::biped::SolveOptions& options);
    /// @brief Have the generators pose what the layers begin with, when the tuning asks for them.
    /// @param input What `animator()` is updated with next.
    void poseBase(const prkos::animator::Input& input);
    /// @return The generators' frame she is drawn from: the layers' own, or `frame`.
    const prkos::animator::Frame& baseFrame() const {
        return base_ ? *base_->frame() : *frame;
    }
    /// @brief Put her pose together from its layers for this frame, when the tuning asks for it.
    void composeLayers(const Arena& arena, const prkos::biped::SolveOptions& options);
    const prkos::biped::Solved& drawnPose() const {
        return layered_ ? *layered_ : generatedPose();
    }
    /// @return The layered animation: what it drew last and in which state. Empty while it is off.
    const prkos::layers::Composer& layers() const {
        return composer_;
    }
    /// @brief Write what each layer of a pose takes, from now on. @param costs Borrowed; null stops it.
    void measureLayers(prkos::layers::LayerCosts* costs) {
        composer_.measure(costs);
    }
    const prkos::layers::Drivers& drivers() const {
        return drivers_;
    }
    /// The pose of the generators, with the steps under a carried bat and of passing another character.
    const prkos::biped::Solved& generatedPose() const {
        return playPose_ ? *playPose_ : frame->solved;
    }
    prkos::math::Vec2 spawn{};

    /// Drawn this frame: the body between its last two fixed steps.
    prkos::math::Vec2 drawnPosition{};
    prkos::math::Vec2 drawnVelocity{};

    // The swing as the game runs it.
    CharacterButtons buttons{};         ///< This frame's.
    prkos::platformer::Intent intent{}; ///< This frame's (with the edges still to be stepped).
    StrikeClock clock;                  ///< When it hits, which side it keeps, which way it aims.
    StrikeClock::Events clockEvents{};  ///< The last fixed step's.
    int launchedIn = 0;                 ///< The last swing that sent a thing off (`StrikeClock::number`).
    std::vector<std::uint32_t> passing; ///< Things in the zone of this swing that wait for the bat.
    double keyAimDeg = 0;               ///< The keys' aim this frame.
    prkos::biped::SwingInput swingIn{}; ///< As the swing's update had it (with the meet's aim).
    Meet meet{};                        ///< This frame's.
    double frameSeconds = 0;            ///< This frame's simulated time.
    /// Her drawn place in the last frame the swing had the body's frame (the meet's `R0`).
    std::optional<prkos::math::Vec2> frameAt;
    /// The level the meet gave the strike as it started, for the seed it met.
    std::optional<std::pair<std::uint32_t, double>> strikeLevel;
    std::optional<PlannedBarrel> lastBarrel; ///< The plan's barrel tested last frame.
    BattingHelp help;
    bool pendingJump = false; // an edge asked for in a frame that had no step yet
    bool pendingAerial = false;
    bool pendingSwing = false;
    /// Crawler to hop over on a change of control, from the request through the landing.
    std::optional<int> crossing;

private:
    std::optional<prkos::biped::Solved> playPose_;
    std::unique_ptr<BasePose> base_; ///< While the tuning asks for the layers.
    prkos::layers::Composer composer_;
    const prkos::biped::Solved* layered_ = nullptr;   ///< The composer's, while the tuning asks for it.
    std::optional<prkos::biped::Solved> layeredPass_; ///< What it composed from while she passes somebody.
    prkos::layers::Drivers drivers_;
    prkos::layers::Aim drawnAim_ = prkos::layers::Aim::Flat; ///< Of the bat's arc: the aim up to the contact.
    /// @return `pose`, solved as `base`, with the steps aside of passing another character; none when she
    /// passes nobody.
    std::optional<prkos::biped::Solved> poseForPass(prkos::biped::Pose pose, const prkos::biped::Solved& base,
                                                    const prkos::biped::SolveOptions& options) const;
    void poseForCarry(const prkos::biped::SolveOptions& options);
    const prkos::biped::Body* rig_;
    const BatterTuning* tuning_;
    std::unique_ptr<prkos::animator::BipedAnimator> animator_;
};

} // namespace seedAndSprocket::play
