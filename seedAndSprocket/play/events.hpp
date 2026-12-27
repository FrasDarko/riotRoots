/// @file
/// @brief What happened in one step of a play session: for sound, the user interface and the game's rules.
/// @details A `Session::step` collects its events in order; they are valid until the next step. Nothing
/// here is drawn: a drawer reads the characters' and seeds' state instead (session.hpp).
///
/// @code
///   for (const PlayEvent& e : session.events()) {
///       if (e.kind == PlayEvent::Kind::Struck) { playHit(e.speed); }       // e.seed, e.character, e.level
///   }
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <cstdint>

namespace seedAndSprocket::play {

/// @brief One thing that happened in a step. Units: game units (4 cm), seconds; speeds as each kind says.
struct PlayEvent {
    enum class Kind : std::uint8_t {
        Spawned,      ///< A seed came to be (`seed`; `character` its owner, or -1).
        Thrown,       ///< A Crawler threw a seed (`character` the Crawler, `seed`, `point` where from).
        ThrowRefused, ///< A Crawler was too far to throw (`value`: the distance, m).
        Bounced,      ///< A seed bounced off the level (`point` where its edge met it, `speed` into it, u/s).
        Landed,       ///< A seed met the level for the first time since it was launched (`point`).
        CameToRest,   ///< A seed stopped (`point`).
        Removed, ///< A seed is gone: it lay long enough, fell out of the arena, aged, burst or was replaced.
        Struck,  ///< A bat hit a seed (`character` the batter, `seed`, `point`, `speed` off the bat in m/s,
                 ///< `value` the shot's level: 0 the ideal way, + higher, - lower).
        Burst,   ///< A struck seed whose kind bursts (`seed`, `point`).
        ThingStruck,  ///< A swing sent off a registered strikeable thing (`thing`, `character`, `swing`,
                      ///< `point` its centre, `speed` the bat's in m/s, `velocity` the way it goes).
        SwingStrike,  ///< A batter's swing started (`swing`: which of hers it is, from 1).
        SwingContact, ///< A batter's bat passed its contact point (`swing`, `speed` m/s).
        SwingEnd,     ///< A batter's swing ended (`swing`).
        BatterLanded, ///< A batter landed from a fall (`value` 1 when rolling out of it).
        TookOff,      ///< A batter left the ground.
        WayChanged, ///< Discrete aiming: the way drawn for the seed met changed (`value` its level): a tick.
    };
    Kind kind = Kind::Spawned;
    int character = -1;      ///< The batter's or Crawler's index in the session, where there is one.
    std::uint32_t seed = 0;  ///< The seed's id, where there is one (ids start at 1).
    std::uint32_t thing = 0; ///< The strikeable thing's id, where there is one.
    prkos::math::Vec2 point{};
    double speed = 0;
    double value = 0;
    /// `ThingStruck`: units/s.
    prkos::math::Vec2 velocity{};
    int swing = 0; ///< Which of the batter's swings it is, or did it, where one did.
};

} // namespace seedAndSprocket::play
