/// @file
/// @brief A batter: the game's biped with a bat, on a platformer body, animated, swinging at seeds.
/// @details One batter is a `prkos::platformer::Body` stepped at the session's fixed step, a
/// `prkos::animator::BipedAnimator` that poses it every drawn frame, and the game's rules between them:
/// what its buttons ask of the body (`intentFor`) and of the swing (`swingInput`: held, the arrows' aim,
/// the settings), the meet's aim and wait handed to the swing as the animator decides the move
/// (battingHelp.hpp), its strikes counted and the plan's barrel kept from the last frame for the hits
/// (strikes.hpp). The session owns the batters and runs them in the prototype's order.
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
#include "play/battingHelp.hpp"
#include "play/controls.hpp"
#include "play/course.hpp"
#include "play/passing.hpp"
#include "play/sliders.hpp"
#include "prkos/motion/animator/bipedAnimator.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/look.hpp"
#include "prkos/motion/biped/style.hpp"
#include "prkos/motion/biped/swingTuning.hpp"
#include "prkos/motion/biped/tuning.hpp"
#include "prkos/motion/platformer/model.hpp"
#include "prkos/motion/platformer/step.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace seedAndSprocket::play {

/// @brief The swing's game settings. A short press is a full swing; held on, the bat stays back until the
/// key is let go.
struct SwingSettings {
    prkos::biped::SwingTuning::Mode mode = prkos::biped::SwingTuning::Mode::Press;
    double chargeSeconds = 0.14; ///< s to a full charge.
    double speed = 1.25;         ///< The strike's tempo (x).
    bool showTrail = true;       ///< Drawing only: the barrel's trail.

    bool operator==(const SwingSettings&) const = default;
};
std::span<const Slider<SwingSettings>> swingSettingsSliders();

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
    /// Units: she watches the nearest seed in the air within this (the prototype: 1.5 x the Crawler's
    /// farthest throw, 30 m).
    double lookRangeUnits = 750;
    prkos::math::ObliqueProjection projection{0, 0.4, 0}; ///< How the scene is drawn.
};

/// @brief The barrel of a strike's plan as it was tested in a frame (`ballsHit`'s `batPrev`).
struct PlannedBarrel {
    int strike = 0; ///< The strike it belongs to.
    prkos::biped::SwingBatPlan barrel{};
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
    /// @return The swing's input from its buttons and the settings (the meet sets the aim and the wait):
    /// the longest wait the timing's `max(waitSeconds, waitMaxSeconds)`.
    prkos::biped::SwingInput swingInput(const CharacterButtons& buttons, const TimingTuning& timing) const;

    /// @brief One fixed step of the body (`intent`'s edges once), and the respawn of a body that fell out.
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
    /// Apply running turns and passing footfalls after locomotion.
    void poseForPlay(const prkos::biped::SolveOptions& options);
    const prkos::biped::Solved& drawnPose() const {
        return playPose_ ? *playPose_ : frame->solved;
    }
    prkos::math::Vec2 spawn{};

    /// Drawn this frame: the body between its last two fixed steps.
    prkos::math::Vec2 drawnPosition{};
    prkos::math::Vec2 drawnVelocity{};

    // The swing as the game runs it.
    CharacterButtons buttons{};         ///< This frame's.
    prkos::platformer::Intent intent{}; ///< This frame's (with the edges still to be stepped).
    double keyAimDeg = 0;               ///< The arrows' aim this frame.
    bool keysAim = false;               ///< The up or the down arrow is held: she aims herself.
    prkos::biped::SwingInput swingIn{}; ///< As the swing's update had it (the meet's aim and wait).
    Meet meet{};                        ///< This frame's.
    double frameSeconds = 0;            ///< This frame's simulated time.
    /// Her drawn place in the last frame the swing had the body's frame (the meet's `R0`).
    std::optional<prkos::math::Vec2> frameAt;
    int strikes = 0; ///< Strikes so far (`ACT.strikeN`).
    /// The level the meet gave the strike at its release, for the seed it met.
    std::optional<std::pair<std::uint32_t, double>> strikeLevel;
    std::optional<PlannedBarrel> lastBarrel; ///< The plan's barrel tested last frame.
    std::vector<std::uint32_t> struckThings; ///< The strikeable things this strike has hit.
    int struckThingsStrike = -1;
    /// Things with a `reach` that were before her since the key of this swing was let go, and the way she
    /// faced then.
    std::vector<std::uint32_t> thingsInReach;
    int thingsFacing = 0;
    double strikeKeyAimDeg = 0; ///< The keys' aim as this strike began.
    bool strikeKeysAim = false; ///< `keysAim` as this strike began.
    BattingHelp help;
    bool pendingJump = false; // an edge asked for in a frame that had no step yet
    bool pendingAerial = false;
    /// Crawler to hop over on a change of control, from the request through the landing.
    std::optional<int> crossing;

private:
    struct RunSwing {
        static constexpr double seconds = .30;
        bool leap = false;
        bool launched = false;
    };
    bool leapNext_ = false;
    std::optional<RunSwing> runSwing_;
    std::optional<prkos::biped::Solved> playPose_;
    void poseForPass(const prkos::biped::SolveOptions& options);
    void poseForTurn(double progress, const prkos::biped::SolveOptions& options);
    const prkos::biped::Body* rig_;
    const BatterTuning* tuning_;
    std::unique_ptr<prkos::animator::BipedAnimator> animator_;
};

} // namespace seedAndSprocket::play
