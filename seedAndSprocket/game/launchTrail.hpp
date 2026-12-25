/// @file
/// @brief The glowing streak an enemy leaves behind it when a bat has sent it flying: from where it was
/// struck, round every bounce, to where it bursts, fading from its far end.
/// @details For the eye only. Times are the session's, so it stands still while play does.
///
/// @code
///   LaunchTrails trails;
///   trails.follow(foes, session.simulatedSeconds());                        // after Enemies::step
///   trails.draw(renderer, view, viewport, levelArena, session.simulatedSeconds());
/// @endcode
#pragma once
#include "arena/levelArena.hpp"
#include "enemies/enemies.hpp"

#include "prkos/geometry/camera.hpp"
#include "prkos/math/vector.hpp"

#include <deque>
#include <vector>

struct SDL_Renderer;

namespace seedAndSprocket {
class LaunchTrails {
public:
    /// How long the glow of a place stays, seconds.
    static constexpr double glowSeconds = .55;

    /// @brief Once a frame, after the enemies' step.
    void follow(const enemies::Enemies& foes, double seconds);
    void draw(SDL_Renderer* renderer, const prkos::Camera& camera, const prkos::Viewport& viewport,
              const arena::LevelArena& level, double seconds) const;

private:
    struct Place {
        double seconds = 0;
        prkos::math::Vec2 at{};
    };
    struct Trail {
        std::uint32_t enemy = 0;
        std::deque<Place> places;
    };
    std::vector<Trail> trails_; ///< One to a launch, the newest last.
};
} // namespace seedAndSprocket
