/// @file
/// @brief What enemies look like: an Aether effect that follows each one in view, one for its end
/// and one for running into another.
/// @details A kind's look is a row of the table in enemyEffects.cpp. An enemy has an effect only while it is
/// near the view, so a level full of them costs what is seen. Colour, light and particles are data
/// (`assets/effects/pollen-orb.json`, `pollen-burst.json`).
///
/// @code
///   EnemyEffects looks;
///   for (const auto& e : foes.events()) { emit(EnemyEffects::endOf(e.what), place(e.position)); }
///   looks.follow(foes, levelArena, particles, nearView);   // before EffectSystem::beginFrame
/// @endcode
#pragma once
#include "arena/levelArena.hpp"
#include "enemies/enemies.hpp"

#include "prkos/aether/system.hpp"

#include <cstdint>
#include <vector>

namespace seedAndSprocket {
class EnemyEffects {
public:
    /// @return The effect an enemy of this kind ends in.
    static const char* endOf(enemies::EnemyKind kind);
    /// The parameter of the end effects that is their fire. Where two enemies run into one another it is 0:
    /// the same shards fly as at their end, without rays, splinters and flash.
    static constexpr const char* fire = "power";
    /// @brief Put the effects where the enemies are drawn now.
    /// @param near The part of the level whose enemies have one, metres.
    /// @return Whether an effect was made: this frame has something to draw.
    bool follow(const enemies::Enemies& foes, const arena::LevelArena& level,
                prkos::aether::EffectSystem& effects, const prkos::aether::PlaneRect& near);

private:
    struct Shown {
        std::uint32_t enemy = 0;      ///< Whose it is (`Enemy::id`).
        prkos::aether::Handle effect; ///< Empty while it has none.
    };
    std::vector<Shown> shown; ///< By the enemy's index.
};
} // namespace seedAndSprocket
