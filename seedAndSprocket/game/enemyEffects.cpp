#include "game/enemyEffects.hpp"

namespace seedAndSprocket {
namespace {
struct Look {
    const char* alive;
    const char* end;
    const char* collision;
};
Look lookOf(enemies::EnemyKind kind) {
    switch (kind) {
    case enemies::EnemyKind::PollenOrb:
        return {"pollen-orb", "pollen-burst", "pollen-shards"};
    }
    return {};
}
} // namespace

const char* EnemyEffects::endOf(enemies::EnemyKind kind) {
    return lookOf(kind).end;
}

const char* EnemyEffects::collisionOf(enemies::EnemyKind kind) {
    return lookOf(kind).collision;
}

bool EnemyEffects::follow(const enemies::Enemies& foes, const arena::LevelArena& level,
                          prkos::aether::EffectSystem& effects, const prkos::aether::PlaneRect& near) {
    bool made = false;
    shown.resize(foes.all().size());
    for (std::size_t i = 0; i < shown.size(); ++i) {
        const enemies::Enemy& enemy = foes.all()[i];
        auto& handle = shown[i];
        const prkos::WorldPoint at = level.toMetres(enemy.drawnPosition);
        if (!enemy.present() || !near.contains(at.x, at.y)) {
            if (handle) {
                effects.kill(handle);
                effects.release(handle);
                handle = {};
            }
            continue;
        }
        const prkos::aether::Transform place{
            .position = at,
            .velocity = {enemy.velocity.x / play::unitsPerMetre, enemy.velocity.y / play::unitsPerMetre}};
        if (!handle) {
            handle = effects.create(lookOf(enemy.kind).alive, place, enemy.id);
            if (handle) {
                effects.start(handle);
                made = true;
            }
        } else {
            effects.setTransform(handle, place);
        }
    }
    return made;
}
} // namespace seedAndSprocket
