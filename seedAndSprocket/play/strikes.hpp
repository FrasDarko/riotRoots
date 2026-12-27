/// @file
/// @brief What a batter's swing hits: the things in the zone before her, and the seeds the barrel meets.
/// @details **Things** (`Strikeables`: the enemies, or whatever else a game registers) need no aim. A swing
/// looks at a zone about the middle of her box while its window is open (strikeClock.hpp); the zone belongs
/// to the box and never follows her pose or the bat, so that a swing hits the same in every state. One swing
/// sends off one thing, the nearest it finds with nothing solid between, at the step of the contact, or as it
/// comes into the zone after that. One that is flying already is hit by the same rules in a larger zone.
///
/// The thing flies the way the up and the down key say in that step (`strikeWay`): straight ahead, or
/// `aimDeg` up or down, to the side the swing keeps. While she runs, jumps or falls, up and down are upright
/// and the thing takes her own speed sideways (`carry`), so that it stays above or below her as she goes on
/// and comes back to her. If another one stands near the way (`seekDeg`, up and down in the air
/// `airSeekDeg`; `seekHeights`) and the way there is free, it goes for the nearest such.
///
/// The hit pushes her back (`SwingSettings::recoil`): in the air away from the way the thing goes, on the
/// ground and on a wall along the ground only. A swing that hits nothing never moves her.
///
/// **Seeds** are met by the barrel itself: each drawn frame of a strike's hitting part the plan's barrel (the
/// swing's `planBat`, which the drawn bat follows within a few cm from `ShotTuning::hitWeight` on) is swept
/// from where it was in the last frame of the same strike to where it is now (`prkos::strike`), against each
/// seed's way in that time. A seed it meets gets the shot's way and speed (shot.hpp) through its kind's
/// `struck` behaviour (seeds.hpp) - the prototype's `ballsHit`. One strike hits a seed once.
///
/// @code
///   Strikeables& things = session.strikeables();
///   std::uint32_t lamp = things.add({.position = {700, 480}, .radius = 6});
///   for (const PlayEvent& e : session.events()) {
///       if (e.kind == PlayEvent::Kind::ThingStruck && e.thing == lamp) { sendOff(e.velocity); }
///   }
/// @endcode
#pragma once
#include "play/batter.hpp"
#include "play/events.hpp"
#include "play/flight.hpp"
#include "play/seeds.hpp"
#include "play/shot.hpp"
#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/vector.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace seedAndSprocket::play {

/// @brief A round thing a bat can hit, in the picture plane (game units).
struct Strikeable {
    std::uint32_t id = 0; ///< 0: `Strikeables::add` gives it one.
    prkos::math::Vec2 position{};
    double radius = 0;
    prkos::math::Vec2 velocity{}; ///< Units/s: where it will be when another is sent at it.
    bool flying = false;          ///< Sent off already: the zone is larger for it, and none is sent at it.
    int space = 0; ///< Things in different ones, such as closed rooms, never meet: none is sent at another's.
};

/// @brief The strikeable things of a session.
class Strikeables {
public:
    /// @return Its id.
    std::uint32_t add(Strikeable thing);
    void move(std::uint32_t id, prkos::math::Vec2 position, prkos::math::Vec2 velocity = {},
              bool flying = false);
    void remove(std::uint32_t id);
    const Strikeable* find(std::uint32_t id) const;
    std::span<const Strikeable> all() const {
        return things_;
    }

private:
    std::vector<Strikeable> things_; ///< By their ids.
    std::uint32_t nextId_ = 1;
};

/// @brief What the hits of things go by.
struct StrikeRules {
    const SwingSettings& swing;
    double height = 44;    ///< Of her box: the measure of the zone.
    double walkSpeed = 35; ///< Units/s: faster than that she runs.
    FlightRules flight;
    prkos::collision::SolidQuery solid;
};

/// @brief A thing a swing hits and where it sends it.
struct Launch {
    std::uint32_t thing = 0;
    prkos::math::Vec2 from{}, direction{}; ///< Its centre; of length 1.
    double speed = 0;                      ///< Units/s.
    prkos::math::Vec2 came{};              ///< Its speed before the hit if it was in flight, units/s.
    std::uint32_t target = 0;              ///< The thing it is sent at; 0: none.
    prkos::math::Vec2 targetAt{};          ///< That one's centre.
};

/// @brief A way out: its direction, of length 1, and how far beside it another thing is still gone for.
struct StrikeWay {
    prkos::math::Vec2 direction{1, 0};
    double seekDeg = 0;
};
/// @param aim Up (+1), down (-1) or straight ahead (0). @param speed The thing's off the bat, units/s.
/// @return Where a swing to `side` sends a thing now.
StrikeWay strikeWay(const Batter& batter, int side, int aim, double speed, const StrikeRules& rules);
/// @return The middle of her box: the zone's.
prkos::math::Vec2 middleOf(const Batter& batter, const StrikeRules& rules);
/// @return About her shoulders, as drawn.
prkos::math::Vec2 shouldersOf(const Batter& batter);
/// @return The nearest thing in the zone on `side` with nothing solid between, or null.
const Strikeable* thingInZone(const Strikeables& things, const Batter& batter, int side,
                              const StrikeRules& rules);
/// @brief The hit of one fixed step, if there is one (call after the batter's step).
std::optional<Launch> strikeThing(Batter& batter, const Strikeables& things, const StrikeRules& rules);
/// @param aim Up (+1), down (-1) or straight ahead (0); none: as the keys are now.
/// @return What a swing now would hit, or the one under way still will, and the way it would go.
std::optional<Launch> launchNow(const Strikeables& things, const Batter& batter, const StrikeRules& rules,
                                std::optional<int> aim = {});

/// @brief How a batter's swing aims now, for a tool that draws it: the zone, the three ways a thing can go
/// and where the others stand from there. Places in units, angles in degrees up from straight ahead, over 90
/// and under -90 behind her.
struct AimPicture {
    int side = 1, aim = 0;                     ///< To the right (+1) or left; the way the keys say now.
    prkos::math::Vec2 zoneLeast{}, zoneMost{}; ///< Corners of the zone, but for a thing's radius.
    std::uint32_t thing = 0;                   ///< What a swing now would hit; 0: nothing.
    prkos::math::Vec2 from{};                  ///< Its centre, or the middle of her box.
    double reach = 0;                          ///< `SwingSettings::seekHeights` in units.
    struct Way {
        double deg = 0, seekDeg = 0; ///< As `StrikeWay`.
    };
    std::array<Way, 3> ways{}; ///< Down, straight ahead, up: see `way`.
    struct Other {
        std::uint32_t thing = 0;
        prkos::math::Vec2 at{};
        double deg = 0, far = 0;  ///< Seen from `from`.
        std::optional<int> way{}; ///< The way it lies in, up (+1), straight ahead or down (-1).
        bool sentAt = false;      ///< It is the one the thing would be sent at that way.
    };
    std::vector<Other> others{}; ///< Those standing within reach, the nearest first.
    /// @param keys Up (+1), straight ahead or down (-1).
    const Way& way(int keys) const {
        return ways[std::size_t(keys + 1)];
    }
    /// @return The direction so many degrees up from straight ahead, of length 1.
    prkos::math::Vec2 direction(double deg) const;
};
AimPicture aimPicture(const Strikeables& things, const Batter& batter, const StrikeRules& rules);

/// @brief The world a frame's seed hits happen in.
struct SeedStrikeWorld {
    const prkos::biped::SwingTuning& swing;
    const ShotTuning& shot;
    const TimingTuning& timing;
    double tempo = 1; ///< The bat's speed, x the shot's.
    prkos::math::ObliqueProjection projection{0, 0.4, 0};
    prkos::collision::SolidQuery solid;
    double frameSeconds = 0; ///< This frame's simulated time.
    double simulatedSeconds = 0;
};

/// @brief One batter's hits of seeds this frame (call after the batter's animation). Seeds struck are
/// reported in `struck` (their look-ahead is stale).
void strikeSeeds(Batter& batter, int batterIndex, Seeds& seeds, const SeedStrikeWorld& world,
                 std::vector<PlayEvent>& events, std::vector<std::uint32_t>& struck);

/// @return The radius a seed of a kind is tested at against the plan's barrel: its own, the barrel's and
/// the reach (the prototype's `ballRad`).
double seedHitRadius(const SeedKind& kind, const ShotTuning& shot);

} // namespace seedAndSprocket::play
