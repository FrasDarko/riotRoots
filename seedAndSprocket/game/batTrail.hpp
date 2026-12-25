/// @file
/// @brief The glowing ribbon a swing leaves in the air: where the barrel passed, fading behind it.
/// @details For the eye only. It takes the bat as it is drawn, once a frame while a strike is out, and draws
/// a smooth curve through those places, brightest at the bat's tip. An Aether effect
/// (`assets/effects/swing-light.json`) goes with the tip and lights what is about it, fading with the ribbon.
/// Times are the session's, so it stands still while play does.
///
/// @code
///   BatTrail trail;                                             // one per batter
///   trail.follow(session.batter(0), session.tuning().batter.swing, session.simulatedSeconds());
///   trail.shine(particles, levelArena.originM(), rise, session.simulatedSeconds()); // before beginFrame
///   trail.draw(renderer, view, viewport, levelArena.originM(), rise, session.simulatedSeconds());
/// @endcode
#pragma once
#include "play/batter.hpp"

#include "prkos/aether/system.hpp"
#include "prkos/geometry/camera.hpp"
#include "prkos/math/vector.hpp"

#include <deque>

struct SDL_Renderer;

namespace seedAndSprocket {
class BatTrail {
public:
    /// How long the glow of a place stays, seconds.
    static constexpr double glowSeconds = .38;

    /// @brief Once a frame, after the session's step.
    void follow(const play::Batter& batter, const prkos::biped::SwingTuning& swing, double seconds);
    /// @param originM Where the session's unit (0, 0) lies in the level. @param rise The level's view
    /// (Perspective::rise).
    void draw(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& viewport,
              prkos::WorldPoint originM, double rise, double seconds) const;

    /// @brief Put the light where the bat's tip is, or was last. @return Whether an effect was made: this
    /// frame has something to draw.
    bool shine(prkos::aether::EffectSystem& effects, prkos::WorldPoint originM, double rise, double seconds);

private:
    /// The barrel in one frame: its inner end and its tip, session units, the depth in z.
    struct Place {
        double seconds = 0;
        prkos::math::Vec3 inner{}, tip{};
    };
    std::deque<Place> places_;
    int strike_ = -1;
    double since_ = 0; ///< When this strike's first place was taken.
    prkos::aether::Handle light_;
};
} // namespace seedAndSprocket
