/// @file
/// @brief The pollen orb: a glowing ball 25 cm across that floats about its home and comes slowly to a
/// character in the same room who has it in the picture. A bat sends it flying (`Enemies`), and it bursts.
/// @details It does no harm yet. After it burst it stays away for `respawnSeconds` and returns to its home,
/// as one does that flew out of the level.
///
/// @code
///   enemies::Enemies foes(arena);
///   for (prkos::math::Vec2 home : enemies::pollenHomes(arena, walks, {.count = 24})) {
///       foes.spawn(enemies::EnemyKind::PollenOrb, home);
///   }
/// @endcode
#pragma once
#include "enemies/enemies.hpp"

#include <span>
#include <vector>

namespace seedAndSprocket::enemies {
/// @brief How a pollen orb looks for the bat and moves, in metres and seconds.
struct PollenOrbTuning {
    double diameterM = .25;
    double driftM = .9, bobM = .28;  ///< How far it strays from its home, sideways and up or down.
    double driftSpeed = .45;         ///< Fastest it floats, m/s.
    double followSpeed = .8;         ///< Fastest it comes to the character in play, m/s.
    double nearM = .95, asideM = .7; ///< It stops this far beside the character, or up to so much further.
    double respawnSeconds = 8;
};

class PollenOrb final : public Behaviour {
public:
    explicit PollenOrb(const PollenOrbTuning& tuning = {}) : tuning_(tuning) {}
    double radius() const override;
    void step(Enemy& enemy, const play::Arena& arena, double seconds,
              std::vector<EnemyEvent>& events) const override;

private:
    void drift(Enemy& enemy, const play::Arena& arena, double seconds) const;
    void follow(Enemy& enemy, const play::Arena& arena, double seconds) const;
    PollenOrbTuning tuning_;
};

/// @brief Where orbs hang in a level that names no places for them.
struct PollenPlacement {
    int count = 24;          ///< The most of them.
    double spacingM = 5;     ///< Between neighbours, at least.
    double heightM = 1.25;   ///< Above the ground: within reach of a bat.
    double clearM = .45;     ///< Free space around a home.
    double fromSpawnM = 2.5; ///< None closer than this to where a character starts.
};
/// @brief Homes along the walkable ground, those nearest the first batter's start first.
/// @param walks The walkable lines, in the arena's units.
std::vector<prkos::math::Vec2> pollenHomes(const play::Arena& arena,
                                           std::span<const std::vector<prkos::math::Vec2>> walks,
                                           const PollenPlacement& placement = {});

/// @brief Homes anywhere in a room, at any height, spread over all of it.
/// @param start None is closer to it than `fromSpawnM`.
/// @param draw Another number gives other places; the same one the same.
/// @param placement Its `heightM` says nothing here. In a room too small for `count` they hang closer
/// together; none in a room without a free place. More of them are the same ones and others.
std::vector<prkos::math::Vec2> pollenHomesIn(const play::Arena& arena, const Room& room,
                                             prkos::math::Vec2 start, std::uint32_t draw,
                                             const PollenPlacement& placement);
} // namespace seedAndSprocket::enemies
