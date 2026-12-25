/// @file
/// @brief The glowing streak an enemy leaves behind it when a bat has sent it flying: from where it was
/// struck, round every bounce, to where it bursts.
/// @details It is an Aether effect (`assets/effects/pollen-streak.json`: colours, widths, softness and
/// light); this keeps the way the enemy has flown and gives it to the effect's beams. The streak comes up
/// softly from where it begins, fades with its age, and goes out softly at the enemy and at a wall that threw
/// it straight back. Times are the session's, so it stands still while play does.
///
/// @code
///   LaunchTrails trails;
///   trails.follow(foes, session.simulatedSeconds());                      // after Enemies::step
///   trails.show(particles, levelArena, session.simulatedSeconds());       // before EffectSystem::beginFrame
/// @endcode
#pragma once
#include "arena/levelArena.hpp"
#include "enemies/enemies.hpp"

#include "prkos/aether/system.hpp"
#include "prkos/math/vector.hpp"

#include <deque>
#include <vector>

namespace seedAndSprocket {
class LaunchTrails {
public:
    /// How long the glow of a place stays, seconds.
    static constexpr double glowSeconds = .7;

    /// @brief Once a frame, after the enemies' step.
    void follow(const enemies::Enemies& foes, double seconds);
    /// @brief Put the effects along the ways. @return Whether one was made: this frame has something to draw.
    bool show(prkos::aether::EffectSystem& effects, const arena::LevelArena& level, double seconds);

private:
    struct Place {
        double seconds = 0;
        double wayM = 0; ///< Flown from where it was struck, metres.
        prkos::math::Vec2 at{};
    };
    struct Trail {
        std::uint32_t enemy = 0;
        std::deque<Place> places;
        prkos::aether::Handle effect;
        void add(double seconds, prkos::math::Vec2 at);
    };
    std::vector<Trail> trails_; ///< One to a launch, the newest last.
};
} // namespace seedAndSprocket
