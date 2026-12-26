#include "game/enemyEffects.hpp"

namespace seedAndSprocket {
namespace {
struct Look {
    const char* alive;
    const char* end;
};
Look lookOf(enemies::EnemyKind kind) {
    switch (kind) {
    case enemies::EnemyKind::PollenOrb:
        return {"pollen-orb", "pollen-burst"};
    }
    return {};
}
} // namespace

const char* EnemyEffects::endOf(enemies::EnemyKind kind) {
    return lookOf(kind).end;
}

bool EnemyEffects::follow(const enemies::Enemies& foes, const arena::LevelArena& level,
                          prkos::aether::EffectSystem& effects, const prkos::aether::PlaneRect& near) {
    followed.clear();
    for (const enemies::Enemy& enemy : foes.all()) {
        followed.push_back({.id = enemy.id,
                            .effect = lookOf(enemy.kind).alive,
                            .place = {.position = level.toMetres(enemy.drawnPosition),
                                      .scale = 1 - .35 * enemy.squash, // pressed by the bat, and off
                                      .velocity = {enemy.velocity.x / play::unitsPerMetre,
                                                   enemy.velocity.y / play::unitsPerMetre}},
                            .present = enemy.present()});
    }
    return shown.follow(followed, effects, near);
}
} // namespace seedAndSprocket
