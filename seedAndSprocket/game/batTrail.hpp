/// @file
/// @brief The glowing ribbon a swing leaves in the air: where the barrel passed, fading behind it.
/// @details For the eye only. It takes the bat as it is drawn, once a frame while a strike is out, and draws
/// a smooth curve through those places, brightest at the bat's tip. Times are the session's, so it stands
/// still while play does.
///
/// @code
///   BatTrail trail;                                             // one per batter
///   trail.follow(session.batter(0), session.tuning().batter.swing, session.simulatedSeconds());
///   trail.draw(renderer, view, viewport, levelArena.originM(), rise, session.simulatedSeconds());
/// @endcode
#pragma once
#include "play/batter.hpp"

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

private:
    /// The barrel in one frame: its inner end and its tip, session units, the depth in z.
    struct Place {
        double seconds = 0;
        prkos::math::Vec3 inner{}, tip{};
    };
    std::deque<Place> places_;
    int strike_ = -1;
};
} // namespace seedAndSprocket
