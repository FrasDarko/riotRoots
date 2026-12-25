/// @file
/// @brief The pollen orb: a glowing ball 25 cm across that floats about its home, comes slowly to a
/// character in the same room who has it in the picture, flies off a bat and
/// explodes on a wall, floor or ceiling. From each it meets it comes back four times in five, at most
/// four times in one flight. One in flight that runs into another sends it flying as well.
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
    double driftM = .9, bobM = .28;  ///< How far it strays from its home, sideways and up or down.
    double driftSpeed = .45;         ///< Fastest it floats, m/s.
    double followSpeed = .8;         ///< Fastest it comes to the character in play, m/s.
    double nearM = .95, asideM = .7; ///< It stops this far beside the character, or up to so much further.
    double reachM = 2;        ///< Every swing this near hits it, from the shoulders of a batter facing it.
    double launchSpeed = 45;  ///< Off the bat, m/s.
    double seekM = 10;        ///< Unless the keys aim, it goes for another orb this near.
    double bounceChance = .8; ///< That it comes back from a wall instead of exploding.
    int mostBounces = 4;      ///< In one flight.
    double bounceKeeps = .85; ///< Share of its speed after each.
    double gravity = 3;       ///< On an orb in flight, m/s²: it is light.
    double respawnSeconds = 8;
};

class PollenOrb final : public Behaviour {
public:
    explicit PollenOrb(const PollenOrbTuning& tuning = {}) : tuning_(tuning) {}
    double radius() const override;
    double reach() const override;
    std::optional<play::ThingFlight> flight() const override;
    double gravity() const override;
    void step(Enemy& enemy, const play::Arena& arena, double seconds,
              std::vector<EnemyEvent>& events) const override;
    void struck(Enemy& enemy, const Hit& hit, std::vector<EnemyEvent>& events) const override;
    void metLevel(Enemy& enemy, prkos::math::Vec2 normal, std::vector<EnemyEvent>& events) const override;
    void metEnemy(Enemy& enemy, prkos::math::Vec2 velocity, std::vector<EnemyEvent>& events) const override;

private:
    void launch(Enemy& enemy, prkos::math::Vec2 velocity, std::vector<EnemyEvent>& events) const;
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
} // namespace seedAndSprocket::enemies
