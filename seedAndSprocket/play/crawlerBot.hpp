/// @file
/// @brief The Crawler: the game's four-legged walking machine, steered by a control source, that throws
/// seeds to a batter.
/// @details The prototype's THE CRAWLER section: `prkos::crawler` carries it over floors, walls and
/// ceilings; this adds the game's side - where it is put (`place`: out of the level upward, its body at
/// its ride height over the ground below), how a frame steps it (`animate`: in steps of at most 1/120 s,
/// smooth slowed down too; out of the arena it is put back), what its buttons ask (steering, letting go,
/// walking slowly) and its throw (`aimThrow`): from the top of its body to a point ahead of the batter at
/// a height, where she will be after the flight time.
///
/// Units: game units (4 cm, y down), seconds; the tunings' sliders show metres.
///
/// @code
///   CrawlerTuning steer;  ThrowTuning pitch;
///   CrawlerBot bot(prkos::crawler::Dimensions{});
///   bot.place(arena, arena.spawns.crawlers[0]);
///   bot.animate(frameSeconds, buttons, arena, steer, 2200, 1100);   // each frame
///   ThrowAim aim = bot.aimThrow(pitch, her.body, 245.25);           // B
/// @endcode
#pragma once
#include "play/controls.hpp"
#include "play/course.hpp"
#include "play/sliders.hpp"
#include "prkos/math/oblique.hpp"
#include "prkos/motion/crawler/crawler.hpp"
#include "prkos/motion/crawler/rig.hpp"
#include "prkos/motion/crawler/state.hpp"
#include "prkos/motion/crawler/tuning.hpp"
#include "prkos/motion/platformer/body.hpp"

#include <span>
#include <string>

namespace seedAndSprocket::play {

/// @brief How the Crawler is steered (the prototype's `CRP`).
struct CrawlerTuning {
    double speed = 3.0 * unitsPerMetre;      ///< u/s it is steered at (3 m/s, the owner's) [D].
    double slowSpeed = 0.4 * unitsPerMetre;  ///< u/s with walk held.
    double acceleration = 3 * unitsPerMetre; ///< u/s^2 at the machine's reference mass (195 kg).
    double clingDeg = 180;      ///< It holds to surfaces up to this steep from the world's up; 180: any.
    double swingSeconds = 0.15; ///< A leg's swing at size 1.
    double stepShare = 0.6;     ///< The stance's longest travel, of the reach.

    bool operator==(const CrawlerTuning&) const = default;
};
std::span<const Slider<CrawlerTuning>> crawlerSliders();
/// @return The machine's sliders (its size, legs, body and mass), as the prototype's Crawler card.
std::span<const Slider<prkos::crawler::Dimensions>> crawlerDimensionSliders();

/// @brief The Crawler's throw (the prototype's pod card, its pitch part).
struct ThrowTuning {
    double maxDistanceUnits = 20 * unitsPerMetre; ///< It throws no farther than this (20 m).
    double flightSeconds = 1.0;                   ///< The flight's time, s.
    double aheadUnits = 0.65 * unitsPerMetre;     ///< To this far ahead of her ...
    /// ... at this height over her feet: where the bat meets it in the strike forward (0.6-0.7 m ahead
    /// and 0.94 m up) [D].
    double highUnits = 0.95 * unitsPerMetre;
    double spinRadPerSecond = 6.3; ///< Thrown tumbling, a turn a second toward her [D].
    double pathSeconds = 8;        ///< Its path ahead predicted this long ...
    int pathBounces = 2;           ///< ... or to this bounce.
    std::string kind = "pod";      ///< The kind it throws.

    bool operator==(const ThrowTuning&) const = default;
};
std::span<const Slider<ThrowTuning>> throwSliders();

/// @brief A throw worked out.
struct ThrowAim {
    prkos::math::Vec2 from{};
    prkos::math::Vec2 to{};
    double distanceMetres = 0;
    bool inReach = false;         ///< Not farther than `ThrowTuning::maxDistanceUnits`.
    prkos::math::Vec2 velocity{}; ///< The pitch that is at `to` after the flight (when in reach).
};

/// @brief One Crawler.
class CrawlerBot {
public:
    explicit CrawlerBot(const prkos::crawler::Dimensions& dimensions = {});

    /// @brief A new size: the legs carry the body to its new ride height as it goes.
    void rebuild(const prkos::crawler::Dimensions& dimensions);
    const prkos::crawler::Dimensions& dimensions() const {
        return dimensions_;
    }
    const prkos::crawler::Rig& rig() const {
        return rig_;
    }

    /// @brief Put it at `at`: out of the level upward, its body at its ride height over the ground below
    /// (none: it falls). Prototype: `crPlace`.
    void place(const Arena& arena, prkos::math::Vec2 at);

    /// @brief One drawn frame: steps of at most `fixedStepSeconds`; out of the arena it is put back at its
    /// spawn. Prototype: `crAnimate`.
    void animate(double frameSeconds, const CharacterButtons& buttons, const Arena& arena,
                 const CrawlerTuning& tuning, double gravity, double maxFallSpeed,
                 const prkos::math::ObliqueProjection& projection, double fixedStepSeconds);

    /// @brief Where a throw to a batter's body would go. Prototype: `throwBall` without the ball.
    ThrowAim aimThrow(const ThrowTuning& tuning, const prkos::platformer::Body& batter, double gravity) const;

    const prkos::crawler::Pose& pose() const {
        return state.pose;
    }
    prkos::crawler::State state{};
    prkos::math::Vec2 spawn{130, 559};

private:
    prkos::crawler::Dimensions dimensions_;
    prkos::crawler::Rig rig_;
};

} // namespace seedAndSprocket::play
