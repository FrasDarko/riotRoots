/// @file
/// @brief The pollen orb: a glowing ball 25 cm across that floats about its home, flies off a bat and
/// explodes on the first wall, floor or ceiling it meets.
/// @details It does no harm yet. After an explosion it stays away for `respawnSeconds` and returns to its
/// home. One that flies out of the level returns in the same way, without an explosion.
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
    double driftM = .9, bobM = .28;      ///< How far it strays from its home, sideways and up or down.
    double driftSpeed = .45;             ///< Fastest it floats, m/s.
    double shotShare = .6;               ///< Share of a seed's speed off the bat it flies off with,
    double slowestM = 12, fastestM = 22; ///< within these, m/s.
    double gravity = 3;                  ///< On an orb in flight, m/s²: it is light.
    double respawnSeconds = 8;
};

class PollenOrb final : public Behaviour {
public:
    explicit PollenOrb(const PollenOrbTuning& tuning = {}) : tuning_(tuning) {}
    double radius() const override;
    void step(Enemy& enemy, const play::Arena& arena, double seconds,
              std::vector<EnemyEvent>& events) const override;
    void struck(Enemy& enemy, const Hit& hit, std::vector<EnemyEvent>& events) const override;

private:
    void drift(Enemy& enemy, const play::Arena& arena, double seconds) const;
    void fly(Enemy& enemy, const play::Arena& arena, double seconds, std::vector<EnemyEvent>& events) const;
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
} // namespace seedAndSprocket::enemies
