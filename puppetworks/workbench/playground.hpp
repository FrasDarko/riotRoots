/// @file
/// @brief The Curves page's batter at play: a flat floor with one hill, her physics body stepped by the
/// movement being tuned, animated by the game's animator, driven by actions from the keyboard or a script.
/// @details As `prkos/motion/animator/README.md` sets a character up: a `platformer::Body` placed in a
/// `platformer::Level`, a `FixedStepLoop` stepping it at the rules' step, a `BipedAnimator` posing her.
/// The tunings it animates by are its own; the model is the page's, passed to every frame, so an edit in a
/// chart or a slider acts on the next step.
///
/// The course (metres, y down): the floor at 0 from -12 to 60 m, and from 24 m a hill - 2.5 m up at 50°
/// (climbed on all fours), a 3 m top, down at 40° (slid) - so the climb's rhythm has a live point too.
///
/// The controls are actions (`prkos::input`), never keys: left, right, jump, up, down, walk, aerial,
/// swing and respawn, bound as the prototype's playground binds them (arrows or A/D, Space/W/Z/K to jump,
/// Shift to walk, S/down to crouch, C the aerial, J/X the swing, R to start again). A press swings, at the
/// game's times (`play::SwingSettings`); meanwhile up and down aim it instead of jumping and crouching.
///
/// @code
///   puppetworks::Playground play;
///   play.respawn(model);
///   prkos::input::Controls& keys = play.controls();             // bindings already set
///   // every frame:
///   const prkos::input::ActionFrame& actions = keys.update(devices);
///   const prkos::animator::Frame& frame = play.advance(1.0 / 60, actions, model);
///   draw(frame.solved);
/// @endcode
#pragma once
#include "prkos/input/controls.hpp"
#include "prkos/motion/animator/fixedStep.hpp"
#include "prkos/motion/biped/swing.hpp"
#include "prkos/motion/biped/swingTuning.hpp"
#include "prkos/motion/platformer/model.hpp"

#include <vector>

namespace puppetworks {

/// @brief The playground's ground: a floor and one hill, as a solid query in game units.
struct Course {
    /// @return The ground's top at x, game units (y down: the hill's top is negative).
    double topAt(double x) const;
    /// @return Whether (x, y), game units, is inside the ground.
    bool operator()(double x, double y) const {
        return y >= topAt(x);
    }
    /// @return The ground's top as a polyline, metres, left to right.
    std::vector<prkos::math::Vec2> outlineMetres() const;
};

/// @brief The playground's actions.
struct PlayActions {
    prkos::input::ActionSet set;
    prkos::input::ActionId left, right, jump, up, down, walk, aerial, swing, respawn;
    PlayActions();
};

class Playground {
public:
    Playground();
    Playground(const Playground&) = delete; // the animator borrows the members
    Playground& operator=(const Playground&) = delete;

    const PlayActions& actions() const {
        return actions_;
    }
    /// @return The keyboard's controls, bound.
    prkos::input::Controls& controls() {
        return controls_;
    }
    /// @return A scripted run for captures and tests: a run right, a jump and a double jump, then the hill.
    prkos::input::ActionScript demo() const;

    /// @brief Put her back at the start, standing.
    void respawn(const prkos::platformer::Model& model);
    /// @brief One drawn frame.
    /// @param frameSeconds Simulated time; held to 1/20 s at most.
    const prkos::animator::Frame& advance(double frameSeconds, const prkos::input::ActionFrame& actions,
                                          const prkos::platformer::Model& model);

    const prkos::platformer::Body& body() const {
        return body_;
    }
    const prkos::animator::Frame* frame() const {
        return frame_;
    }
    const prkos::biped::Body& rig() const {
        return rig_;
    }
    const prkos::biped::Tuning& tuning() const {
        return motion_;
    }
    const Course& course() const {
        return course_;
    }
    /// @return The intent the last frame asked of the body.
    const prkos::platformer::Intent& intent() const {
        return intent_;
    }
    double styleLevel = 0.5; ///< The style layer's level, 0..1.

private:
    PlayActions actions_;
    prkos::input::Controls controls_;
    prkos::biped::Body rig_;
    prkos::biped::Tuning motion_{};
    prkos::biped::SwingTuning swing_{};
    prkos::biped::StyleTuning style_{};
    prkos::biped::LookTuning look_{};
    Course course_{};
    prkos::platformer::Level level_;
    prkos::platformer::Body body_{};
    prkos::animator::BipedAnimator animator_;
    prkos::animator::FixedStepLoop loop_{};
    prkos::platformer::Intent intent_{};
    prkos::biped::SwingCue strike_{}; ///< The last swing.
    const prkos::animator::Frame* frame_ = nullptr;
};

} // namespace puppetworks
