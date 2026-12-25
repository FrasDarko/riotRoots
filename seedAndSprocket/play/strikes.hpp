/// @file
/// @brief What a batter's bat hits: seeds, and any other thing a game registers as strikeable.
/// @details Each drawn frame of a strike's hitting part the plan's barrel (the swing's `planBat`, which
/// the drawn bat follows within a few cm from `ShotTuning::hitWeight` on) is swept from where it was in
/// the last frame of the same strike to where it is now (`prkos::strike`). It is tested against
///
/// - every **seed**, moving from where it was drawn in the last frame to where it is drawn now: a seed
///   it meets gets the shot's way and speed (shot.hpp) through its kind's `struck` behaviour (seeds.hpp)
///   - the prototype's `ballsHit`; and
/// - every **strikeable thing** (`Strikeables`): a round or capsule-shaped target with an id, a depth
///   range and a velocity that the game keeps up to date (a lamp, a crate, a switch, another character's
///   box). A thing that is hit gets a `ThingStruck` event; what it does is the game's.
///
/// One strike hits a seed or a thing once.
///
/// A thing with a `reach` needs no aim: every strike hits it that has it before the batter and in reach of
/// her shoulders, with no wall between, at any moment from the release of the key on. The hit falls at the
/// strike's contact, and the thing is sent where the keys aim, not where the bat happened to pass it.
///
/// When neither the up nor the down key aims, such a thing with a `flight` goes for the nearest other one
/// that has one and that it can reach on a free way before the batter: the two run into one another. Things
/// the same strike hits, and things in flight, are nothing to go for.
///
/// @code
///   Strikeables& things = session.strikeables();
///   std::uint32_t lamp = things.add({.shape = prkos::strike::TargetShape::Round, .position = {700, 480},
///                                    .radius = 6});
///   for (const PlayEvent& e : session.events()) {
///       if (e.kind == PlayEvent::Kind::ThingStruck && e.thing == lamp) { breakLamp(e.speed); }
///   }
/// @endcode
#pragma once
#include "play/batter.hpp"
#include "play/events.hpp"
#include "play/seeds.hpp"
#include "play/shot.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/strike/strike.hpp"

#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace seedAndSprocket::play {

/// @brief How a thing flies off a bat: to find its way to another one.
struct ThingFlight {
    double speed = 0;   ///< Units a second, whatever the strike.
    double gravity = 0; ///< Units/s², downwards.
    double seeks = 0;   ///< It goes for another thing with a flight that is this near, units.
};

/// @brief A thing a bat can hit, in the picture plane (game units).
struct Strikeable {
    std::uint32_t id = 0; ///< 0: `Strikeables::add` gives it one.
    prkos::strike::TargetShape shape = prkos::strike::TargetShape::Round;
    prkos::math::Vec2 position{}; ///< Its centre (round) or first end (capsule) now.
    prkos::math::Vec2 axis{};     ///< Capsule: from the first end to the second.
    double radius = 0;
    double reach =
        0; ///< Hit by every strike of a batter this near who faces it, units; 0: only where the barrel goes.
    std::optional<ThingFlight>
        flight{}; ///< With a `reach`: unless the keys aim, it goes for another such thing.
    /// The bat's point must lie at a depth in this range (world z, 0 the walk line); unbounded: anything
    /// drawn over it.
    double depthMin = -std::numeric_limits<double>::infinity();
    double depthMax = std::numeric_limits<double>::infinity();
    prkos::math::Vec2 velocity{}; ///< Its own, units/s: for the closing speed reported.
    /// Where it was the last frame; unset for a thing new this frame (its way is its place).
    std::optional<prkos::math::Vec2> positionBefore{};
};

/// @brief The strikeable things of a session.
class Strikeables {
public:
    /// @return Its id.
    std::uint32_t add(Strikeable thing);
    /// @brief Move a thing (its way this frame is from where it was to here).
    void move(std::uint32_t id, prkos::math::Vec2 position, prkos::math::Vec2 velocity = {});
    void remove(std::uint32_t id);
    Strikeable* find(std::uint32_t id);
    std::span<const Strikeable> all() const {
        return things_;
    }
    /// @brief End of a drawn frame: where each is becomes where it was.
    void endFrame();

private:
    std::vector<Strikeable> things_;
    std::uint32_t nextId_ = 1;
};

/// @brief The world a frame's hits happen in.
struct StrikeWorld {
    const prkos::biped::SwingTuning& swing;
    const ShotTuning& shot;
    const TimingTuning& timing;
    double tempo = 1; ///< The swing's tempo.
    prkos::math::ObliqueProjection projection{0, 0.4, 0};
    prkos::collision::SolidQuery solid;
    double frameSeconds = 0; ///< This frame's simulated time: the bat's speed is over it.
    double simulatedSeconds = 0;
};

/// @brief One batter's hits this frame (call after the batter's animation). Seeds struck are reported
/// in `struck` (their look-ahead is stale).
void strikeFrame(Batter& batter, int batterIndex, Seeds& seeds, Strikeables& things, const StrikeWorld& world,
                 std::vector<PlayEvent>& events, std::vector<std::uint32_t>& struck);

/// @return Where a batter's reach for things is measured from: about her shoulders.
prkos::math::Vec2 reachFrom(const Batter& batter);
/// @brief A thing in a batter's reach, and where a strike now would send it.
struct Launch {
    std::uint32_t thing = 0;
    prkos::math::Vec2 from{}, direction{}; ///< Its centre; of length 1.
    std::uint32_t target = 0;              ///< The thing it is sent at (`Strikeable::flight`); 0: none.
    prkos::math::Vec2 targetAt{};          ///< That one's centre.
};
/// @brief What a press of the swing now would hit without aiming, and the way each would go.
std::vector<Launch> launchesNow(const Strikeables& things, const Batter& batter, const ShotTuning& shot,
                                prkos::collision::SolidQuery solid);
/// @return The nearest thing with a `reach` that a batter has before her and in reach, or null.
const Strikeable* thingInReach(const Strikeables& things, const Batter& batter,
                               prkos::collision::SolidQuery solid);

/// @return The radius a seed of a kind is tested at against the plan's barrel: its own, the barrel's and
/// the reach (the prototype's `ballRad`).
double seedHitRadius(const SeedKind& kind, const ShotTuning& shot);

} // namespace seedAndSprocket::play
